/*
 * coolant_pump_drv.c - Isolated QNX user-space coolant pump driver (faulted & respawned in Act 2).
 * QNX is a descriptor only. Not affiliated with BlackBerry/QNX.
 * SPDX-License-Identifier: Apache-2.0
 */
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/slog2.h>
#include <unistd.h>

static volatile sig_atomic_t g_run = 1;
static void on_sig(int s) { (void)s; g_run = 0; }

int main(void) {
    signal(SIGINT, on_sig);
    signal(SIGTERM, on_sig);

    slog2_buffer_t slog = NULL;
    slog2_buffer_set_config_t cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.buffer_set_name = "coolant_pump_drv";
    cfg.num_buffers = 1;
    cfg.verbosity_level = SLOG2_INFO;
    cfg.buffer_config[0].buffer_name = "pump";
    cfg.buffer_config[0].num_pages = 2;
    slog2_register(&cfg, &slog, 0);

    if (slog) slog2f(slog, 200, SLOG2_INFO, "DRV_OK: coolant_pump_drv online pid=%d", (int)getpid());
    while (g_run) {
        sleep(1);
    }
    if (slog) slog2f(slog, 201, SLOG2_WARNING, "DRV_STOP: coolant_pump_drv exiting");
    return 0;
}
