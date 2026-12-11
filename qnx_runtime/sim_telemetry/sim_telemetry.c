/*
 * sim_telemetry.c - 100 Hz simulated EV plant feeding /dev/vehicle/state on QNX OS 8.0.
 * QNX is a descriptor only. Not affiliated with BlackBerry/QNX.
 * SPDX-License-Identifier: Apache-2.0
 */
#include "apex_vehicle.h"

#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/slog2.h>
#include <time.h>
#include <unistd.h>

static volatile sig_atomic_t g_run = 1;
static void on_sig(int s) { (void)s; g_run = 0; }

int main(void) {
    signal(SIGINT, on_sig);
    signal(SIGTERM, on_sig);

    int fd = open("/dev/vehicle/state", O_RDWR);
    if (fd < 0) {
        perror("open /dev/vehicle/state");
        return 1;
    }

    apex_vehicle_state_t st;
    memset(&st, 0, sizeof(st));
    st.speed_kph = 78.0f;
    st.gear = APEX_GEAR_DRIVE;
    st.surface = APEX_SURF_DRY_TARMAC;
    st.pump_alive = 1;
    st.ambient_lux = 400.0f;
    st.slip_ratio = 0.04f;
    st.inverter_c = 64.0f;
    st.coolant_c = 58.0f;
    st.hvac_kw = 2.4f;
    st.torque_split_front = 0.30f;
    st.regen_pct = 0.70f;
    st.max_speed_kph = 130.0f;
    st.max_torque_scale = 1.00f;
    st.hvac_power_cap_kw = 6.0f;
    st.headlights_on = 1;

    struct timespec ts = {0, 10000000L}; /* 10 ms = 100 Hz */
    while (g_run) {
        devctl(fd, DCMD_VEH_UPDATE_STATE, &st, sizeof(st), NULL);
        nanosleep(&ts, NULL);
    }

    close(fd);
    return 0;
}
