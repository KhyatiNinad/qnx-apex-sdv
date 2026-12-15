/*
 * vehicle_rm.c - Tier 0 Hard-RT Resource Manager (/dev/vehicle/) for QNX OS 8.0.
 *
 * Design highlights:
 * - Registers /dev/vehicle/{state,chassis,thermal,rules,events} via resmgr_attach().
 * - Channel created with _NTO_CHF_DISCONNECT | _NTO_CHF_COID_DISCONNECT (decoupled RT tick thread).
 * - Dedicated 100 Hz SCHED_FIFO prio 50 thread pinned to Core 0 (mlockall, zero malloc).
 * - DCMD_VEH_RESPAWN_PUMP signals a dedicated low-priority supervisor thread (pinned off Core 0)
 *   to call posix_spawn(); never calls posix_spawn() inside the 100 Hz RT thread.
 * - Uses slog2_register() / slog2f() for structured QNX 8.0 logging.
 *
 * QNX is a descriptor only. Not affiliated with BlackBerry/QNX.
 * SPDX-License-Identifier: Apache-2.0
 */
#include "apex_rules.h"
#include "apex_vehicle.h"

#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <sched.h>
#include <signal.h>
#include <spawn.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/dispatch.h>
#include <sys/iofunc.h>
#include <sys/mman.h>
#include <sys/neutrino.h>
#include <sys/resmgr.h>
#include <sys/slog2.h>
#include <sys/syspage.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define NODE_STATE   0
#define NODE_CHASSIS 1
#define NODE_THERMAL 2
#define NODE_RULES   3
#define NODE_EVENTS  4
#define NODE_COUNT   5

#define PULSE_TICK_100HZ (_PULSE_CODE_MINAVAIL + 1)

typedef struct {
    iofunc_attr_t attr;
    int           node_id;
} veh_ocb_attr_t;

static veh_ocb_attr_t      g_node_attrs[NODE_COUNT];
static slog2_buffer_t      g_slog = NULL;
static volatile sig_atomic_t g_running = 1;
static int                 g_chid = -1;

static pthread_mutex_t     g_state_mtx = PTHREAD_MUTEX_INITIALIZER;
static apex_vehicle_state_t g_state;
static apex_rule_engine_t   g_engine;

/* Low-priority supervisor thread state for non-blocking DCMD_VEH_RESPAWN_PUMP */
static pthread_mutex_t     g_respawn_mtx = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t      g_respawn_cv = PTHREAD_COND_INITIALIZER;
static int                 g_respawn_requested = 0;
static pid_t               g_pump_pid = -1;
static char                g_pump_bin[256] = "/opt/apex/bin/coolant_pump_drv";

/* Bounded ring buffer for /dev/vehicle/events */
#define EVENT_LOG_LINES 16
#define EVENT_LINE_LEN  160
static char                g_events[EVENT_LOG_LINES][EVENT_LINE_LEN];
static int                 g_event_head = 0;

/* Bounded zero-malloc timing samples for 100 Hz Grade-C execution & cadence telemetry */
#define TIMING_WINDOW 512
static uint32_t            g_exec_ns[TIMING_WINDOW];
static uint32_t            g_jitter_ns[TIMING_WINDOW];
static uint32_t            g_sample_count = 0;

static int cmp_u32(const void *a, const void *b) {
    uint32_t va = *(const uint32_t *)a;
    uint32_t vb = *(const uint32_t *)b;
    return (va > vb) - (va < vb);
}

static void compute_p99_us(double *out_exec_p99_us, double *out_jitter_p99_us, uint32_t *out_n) {
    uint32_t n = g_sample_count < TIMING_WINDOW ? g_sample_count : TIMING_WINDOW;
    if (n == 0) {
        *out_exec_p99_us = 0.0;
        *out_jitter_p99_us = 0.0;
        *out_n = 0;
        return;
    }
    uint32_t tmp_e[TIMING_WINDOW];
    uint32_t tmp_j[TIMING_WINDOW];
    memcpy(tmp_e, g_exec_ns, n * sizeof(uint32_t));
    memcpy(tmp_j, g_jitter_ns, n * sizeof(uint32_t));
    qsort(tmp_e, n, sizeof(uint32_t), cmp_u32);
    qsort(tmp_j, n, sizeof(uint32_t), cmp_u32);
    uint32_t idx = (n * 99u) / 100u;
    if (idx >= n) idx = n - 1;
    *out_exec_p99_us = (double)tmp_e[idx] / 1000.0;
    *out_jitter_p99_us = (double)tmp_j[idx] / 1000.0;
    *out_n = n;
}

static void record_event(const char *msg) {
    pthread_mutex_lock(&g_state_mtx);
    snprintf(g_events[g_event_head], EVENT_LINE_LEN, "%s", msg ? msg : "");
    g_event_head = (g_event_head + 1) % EVENT_LOG_LINES;
    pthread_mutex_unlock(&g_state_mtx);
    if (g_slog) {
        slog2f(g_slog, 100, SLOG2_INFO, "%s", msg ? msg : "");
    }
}

static void handle_sig(int sig) {
    (void)sig;
    g_running = 0;
}

static void pin_to_core(int core_idx) {
    unsigned num_cpus = _syspage_ptr->num_cpu;
    if (num_cpus == 0) num_cpus = 1;
    unsigned target = (unsigned)core_idx % num_cpus;
    unsigned mask = 1u << target;
    ThreadCtl(_NTO_TCTL_RUNMASK, (void *)(uintptr_t)mask);
}

static void *rt_100hz_thread(void *arg) {
    (void)arg;
    struct sched_param sp;
    memset(&sp, 0, sizeof(sp));
    sp.sched_priority = 50;
    pthread_setschedparam(pthread_self(), SCHED_FIFO, &sp);
    pin_to_core(0);

    int tick_chid = ChannelCreate(_NTO_CHF_PRIVATE);
    if (tick_chid < 0) return NULL;
    int coid = ConnectAttach(0, 0, tick_chid, _NTO_SIDE_CHANNEL, 0);
    if (coid < 0) {
        ChannelDestroy(tick_chid);
        return NULL;
    }

    struct sigevent ev;
    SIGEV_PULSE_INIT(&ev, coid, 50, PULSE_TICK_100HZ, 0);

    timer_t tid;
    if (timer_create(CLOCK_MONOTONIC, &ev, &tid) != 0) {
        ConnectDetach(coid);
        ChannelDestroy(tick_chid);
        return NULL;
    }

    struct itimerspec its;
    its.it_value.tv_sec = 0;
    its.it_value.tv_nsec = 10000000L; /* 10 ms = 100 Hz */
    its.it_interval.tv_sec = 0;
    its.it_interval.tv_nsec = 10000000L;
    timer_settime(tid, 0, &its, NULL);

    uint64_t cps = SYSPAGE_ENTRY(qtime)->cycles_per_sec;
    if (cps == 0) cps = 1000000000ULL;
    uint64_t prev_tick_cyc = 0;

    while (g_running) {
        struct _pulse pulse;
        int rcvid = MsgReceivePulse(tick_chid, &pulse, sizeof(pulse), NULL);
        if (rcvid == 0 && pulse.code == PULSE_TICK_100HZ) {
            uint64_t t0 = ClockCycles();
            pthread_mutex_lock(&g_state_mtx);
            apex_eval_100hz_tick(&g_engine, &g_state);
            uint64_t t1 = ClockCycles();
            uint64_t exec_ns = ((__uint128_t)(t1 - t0) * 1000000000ULL) / cps;
            uint64_t jitter_ns = 0;
            if (prev_tick_cyc != 0) {
                uint64_t period_ns = ((__uint128_t)(t0 - prev_tick_cyc) * 1000000000ULL) / cps;
                jitter_ns = period_ns >= 10000000ULL ? (period_ns - 10000000ULL) : (10000000ULL - period_ns);
            }
            prev_tick_cyc = t0;
            uint32_t slot = g_sample_count % TIMING_WINDOW;
            g_exec_ns[slot] = exec_ns > 0xFFFFFFFFULL ? 0xFFFFFFFFU : (uint32_t)exec_ns;
            g_jitter_ns[slot] = jitter_ns > 0xFFFFFFFFULL ? 0xFFFFFFFFU : (uint32_t)jitter_ns;
            g_sample_count++;
            pthread_mutex_unlock(&g_state_mtx);
        }
    }

    timer_delete(tid);
    ConnectDetach(coid);
    ChannelDestroy(tick_chid);
    return NULL;
}

static void *pump_supervisor_thread(void *arg) {
    (void)arg;
    unsigned num_cpus = _syspage_ptr->num_cpu;
    if (num_cpus > 1) {
        pin_to_core(1); /* Keep posix_spawn() off Core 0 */
    }

    while (g_running) {
        pthread_mutex_lock(&g_respawn_mtx);
        while (!g_respawn_requested && g_running) {
            pthread_cond_wait(&g_respawn_cv, &g_respawn_mtx);
        }
        int do_spawn = g_respawn_requested;
        g_respawn_requested = 0;
        pthread_mutex_unlock(&g_respawn_mtx);

        if (!do_spawn || !g_running) continue;

        if (g_pump_pid > 0) {
            int st = 0;
            waitpid(g_pump_pid, &st, WNOHANG);
        }

        char *const argv[] = {g_pump_bin, NULL};
        pid_t new_pid = -1;
        int rc = posix_spawn(&new_pid, g_pump_bin, NULL, NULL, argv, NULL);
        if (rc == 0) {
            g_pump_pid = new_pid;
            pthread_mutex_lock(&g_state_mtx);
            g_state.pump_alive = 1;
            pthread_mutex_unlock(&g_state_mtx);
            char msg[128];
            snprintf(msg, sizeof(msg), "WrenchOS: respawned coolant_pump_drv pid=%d", (int)new_pid);
            record_event(msg);
        } else {
            char msg[128];
            snprintf(msg, sizeof(msg), "WrenchOS: posix_spawn failed rc=%d (%s)", rc, strerror(rc));
            record_event(msg);
        }
    }
    return NULL;
}

static int io_read(resmgr_context_t *ctp, io_read_t *msg, RESMGR_OCB_T *ocb) {
    int status = iofunc_read_verify(ctp, msg, ocb, NULL);
    if (status != EOK) return status;
    if ((msg->i.xtype & _IO_XTYPE_MASK) != _IO_XTYPE_NONE) return ENOSYS;

    veh_ocb_attr_t *va = (veh_ocb_attr_t *)ocb->attr;
    char buf[1024];
    int len = 0;

    pthread_mutex_lock(&g_state_mtx);
    switch (va->node_id) {
        case NODE_STATE:
            len = snprintf(buf, sizeof(buf),
                "{\"tick_100hz\":%llu,\"speed_kph\":%.1f,\"surface\":\"%s\",\"slip_ratio\":%.3f,"
                "\"inverter_c\":%.1f,\"coolant_c\":%.1f,\"pump_alive\":%s,\"limp_active\":%s,"
                "\"torque_split_front\":%.2f,\"regen_pct\":%.2f,\"headlights_on\":%s,\"mirrors_folded\":%s}\n",
                (unsigned long long)g_state.tick_100hz, g_state.speed_kph,
                apex_surface_name((apex_surface_t)g_state.surface), g_state.slip_ratio,
                g_state.inverter_c, g_state.coolant_c,
                g_state.pump_alive ? "true" : "false", g_state.limp_active ? "true" : "false",
                g_state.torque_split_front, g_state.regen_pct,
                g_state.headlights_on ? "true" : "false", g_state.mirrors_folded ? "true" : "false");
            break;
        case NODE_CHASSIS:
            len = snprintf(buf, sizeof(buf),
                "{\"torque_split_front\":%.2f,\"regen_pct\":%.2f,\"damper_mode\":%u,\"max_speed_kph\":%.1f}\n",
                g_state.torque_split_front, g_state.regen_pct, (unsigned)g_state.damper_mode, g_state.max_speed_kph);
            break;
        case NODE_THERMAL:
            len = snprintf(buf, sizeof(buf),
                "{\"inverter_c\":%.1f,\"coolant_c\":%.1f,\"pump_alive\":%s,\"hvac_kw\":%.2f,\"limp_active\":%s}\n",
                g_state.inverter_c, g_state.coolant_c, g_state.pump_alive ? "true" : "false",
                g_state.hvac_kw, g_state.limp_active ? "true" : "false");
            break;
        case NODE_RULES: {
            double exec_p99_us = 0.0, jitter_p99_us = 0.0;
            uint32_t n_samp = 0;
            compute_p99_us(&exec_p99_us, &jitter_p99_us, &n_samp);
            len = snprintf(buf, sizeof(buf),
                "{\"rule_count\":%d,\"last_fired_mask\":%u,\"samples\":%u,\"exec_p99_us\":%.2f,\"tick_jitter_p99_us\":%.2f}\n",
                g_engine.rule_count, g_engine.last_fired_mask, n_samp, exec_p99_us, jitter_p99_us);
            break;
        }
        case NODE_EVENTS: {
            int pos = 0;
            for (int i = 0; i < EVENT_LOG_LINES; ++i) {
                int idx = (g_event_head + i) % EVENT_LOG_LINES;
                if (g_events[idx][0] != '\0' && pos + 4 < (int)sizeof(buf)) {
                    pos += snprintf(buf + pos, sizeof(buf) - (size_t)pos, "%s\n", g_events[idx]);
                }
            }
            len = pos;
            break;
        }
        default:
            len = 0;
            break;
    }
    pthread_mutex_unlock(&g_state_mtx);

    if (ocb->offset >= len) return 0;
    int nbytes = len - (int)ocb->offset;
    if (nbytes > (int)msg->i.nbytes) nbytes = (int)msg->i.nbytes;
    MsgReply(ctp->rcvid, nbytes, buf + ocb->offset, (size_t)nbytes);
    ocb->offset += nbytes;
    return _RESMGR_NOREPLY;
}

static int io_devctl(resmgr_context_t *ctp, io_devctl_t *msg, RESMGR_OCB_T *ocb) {
    int status = iofunc_devctl_default(ctp, msg, ocb);
    if (status != _RESMGR_DEFAULT) return status;

    void *data = _DEVCTL_DATA(msg->i);
    int dcmd = msg->i.dcmd;

    if (dcmd == (int)DCMD_VEH_SET_CHASSIS) {
        const apex_chassis_cmd_t *cmd = (const apex_chassis_cmd_t *)data;
        pthread_mutex_lock(&g_state_mtx);
        g_state.torque_split_front = cmd->torque_split_front;
        g_state.regen_pct = cmd->regen_pct;
        g_state.max_speed_kph = cmd->max_speed_kph;
        g_state.damper_mode = cmd->damper_mode;
        pthread_mutex_unlock(&g_state_mtx);
        record_event("PitWall: DCMD_VEH_SET_CHASSIS applied");
        return EOK;
    }

    if (dcmd == (int)DCMD_VEH_SET_LIMP) {
        const apex_limp_cmd_t *cmd = (const apex_limp_cmd_t *)data;
        pthread_mutex_lock(&g_state_mtx);
        g_state.max_torque_scale = cmd->max_torque_scale;
        g_state.hvac_power_cap_kw = cmd->hvac_power_cap_kw;
        g_state.limp_active = cmd->limp_active;
        pthread_mutex_unlock(&g_state_mtx);
        record_event("WrenchOS: DCMD_VEH_SET_LIMP applied");
        return EOK;
    }

    if (dcmd == (int)DCMD_VEH_RESPAWN_PUMP) {
        pthread_mutex_lock(&g_respawn_mtx);
        g_respawn_requested = 1;
        pthread_cond_signal(&g_respawn_cv);
        pthread_mutex_unlock(&g_respawn_mtx);
        return EOK;
    }

    if (dcmd == (int)DCMD_VEH_DEPLOY_RULE) {
        apex_rule_deploy_t *dep = (apex_rule_deploy_t *)data;
        pthread_mutex_lock(&g_state_mtx);
        apex_deploy_rule_json(&g_engine, &g_state, dep);
        pthread_mutex_unlock(&g_state_mtx);
        record_event(dep->accepted ? "TorqueForge: Rule ACCEPTED at 100 Hz" : dep->violation_code);
        return _RESMGR_PTR(ctp, &msg->o, sizeof(msg->o) + sizeof(apex_rule_deploy_t));
    }

    if (dcmd == (int)DCMD_VEH_UPDATE_STATE) {
        const apex_vehicle_state_t *st = (const apex_vehicle_state_t *)data;
        pthread_mutex_lock(&g_state_mtx);
        uint64_t tick = g_state.tick_100hz;
        g_state = *st;
        g_state.tick_100hz = tick;
        pthread_mutex_unlock(&g_state_mtx);
        return EOK;
    }

    return ENOSYS;
}

int main(int argc, char *argv[]) {
    for (int i = 1; i + 1 < argc; ++i) {
        if (strcmp(argv[i], "--pump-bin") == 0) {
            snprintf(g_pump_bin, sizeof(g_pump_bin), "%s", argv[i + 1]);
        }
    }

    signal(SIGINT, handle_sig);
    signal(SIGTERM, handle_sig);
    mlockall(MCL_CURRENT | MCL_FUTURE);

    slog2_buffer_set_config_t scfg;
    memset(&scfg, 0, sizeof(scfg));
    scfg.buffer_set_name = "apex_vehicle_rm";
    scfg.num_buffers = 1;
    scfg.verbosity_level = SLOG2_INFO;
    scfg.buffer_config[0].buffer_name = "vehicle";
    scfg.buffer_config[0].num_pages = 4;
    slog2_register(&scfg, &g_slog, 0);

    memset(&g_state, 0, sizeof(g_state));
    g_state.speed_kph = 78.0f;
    g_state.gear = APEX_GEAR_DRIVE;
    g_state.surface = APEX_SURF_DRY_TARMAC;
    g_state.pump_alive = 1;
    g_state.ambient_lux = 400.0f;
    g_state.slip_ratio = 0.04f;
    g_state.inverter_c = 64.0f;
    g_state.coolant_c = 58.0f;
    g_state.hvac_kw = 2.4f;
    g_state.torque_split_front = 0.30f;
    g_state.regen_pct = 0.70f;
    g_state.max_speed_kph = 130.0f;
    g_state.max_torque_scale = 1.00f;
    g_state.hvac_power_cap_kw = 6.0f;
    g_state.headlights_on = 1;
    apex_rule_engine_init(&g_engine);

    g_chid = ChannelCreate(_NTO_CHF_DISCONNECT | _NTO_CHF_COID_DISCONNECT);
    if (g_chid < 0) {
        perror("ChannelCreate");
        return 1;
    }

    dispatch_t *dpp = dispatch_create_channel(g_chid, DISPATCH_FLAG_NOLOCK);
    if (!dpp) {
        perror("dispatch_create_channel");
        return 1;
    }

    resmgr_connect_funcs_t cfuncs;
    resmgr_io_funcs_t iofuncs;
    iofunc_func_init(_RESMGR_CONNECT_NFUNCS, &cfuncs, _RESMGR_IO_NFUNCS, &iofuncs);
    iofuncs.read = io_read;
    iofuncs.devctl = io_devctl;

    const char *paths[NODE_COUNT] = {
        "/dev/vehicle/state",
        "/dev/vehicle/chassis",
        "/dev/vehicle/thermal",
        "/dev/vehicle/rules",
        "/dev/vehicle/events"
    };

    resmgr_attr_t rattr;
    memset(&rattr, 0, sizeof(rattr));
    rattr.nparts_max = 1;
    rattr.msg_max_size = 4096;

    for (int i = 0; i < NODE_COUNT; ++i) {
        iofunc_attr_init(&g_node_attrs[i].attr, S_IFCHR | 0666, NULL, NULL);
        g_node_attrs[i].node_id = i;
        if (resmgr_attach(dpp, &rattr, paths[i], _FTYPE_ANY, 0, &cfuncs, &iofuncs, &g_node_attrs[i].attr) < 0) {
            perror(paths[i]);
            return 1;
        }
    }

    pthread_t rt_tid, sup_tid;
    pthread_create(&rt_tid, NULL, rt_100hz_thread, NULL);
    pthread_create(&sup_tid, NULL, pump_supervisor_thread, NULL);

    record_event("vehicle_rm: /dev/vehicle/* mounted (100 Hz SCHED_FIFO 50)");

    dispatch_context_t *ctp = dispatch_context_alloc(dpp);
    while (g_running) {
        if (dispatch_block(ctp) == NULL) continue;
        dispatch_handler(ctp);
    }

    pthread_cond_broadcast(&g_respawn_cv);
    pthread_join(rt_tid, NULL);
    pthread_join(sup_tid, NULL);
    dispatch_context_free(ctp);
    return 0;
}
