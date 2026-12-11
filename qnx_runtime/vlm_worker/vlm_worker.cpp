/*
 * vlm_worker.cpp - Tier 2A VLM Vision Worker for QNX Apex-SDV.
 * Reuses qnx-vlm-pipeline (qnx_vlm_pipeline::vlm_core: FrameQueue + VlmPipeline)
 * talking to QNX's official llama.cpp APK (llama-server --mmproj on :8080).
 *
 * QNX is a descriptor only. Not affiliated with BlackBerry/QNX.
 * SPDX-License-Identifier: Apache-2.0
 */
#include "frame_queue.h"
#include "vlm_pipeline.h"

#include <cstring>
#include <iostream>
#include <string>
#include <vector>

#ifdef __QNXNTO__
#include <sys/neutrino.h>
#include <sys/procmgr.h>
#include <sys/syspage.h>
#endif

int main(int argc, char* argv[]) {
    vlm::VlmConfig cfg;
    cfg.server_endpoint = "127.0.0.1:8080";
    cfg.max_tokens = 48;
    cfg.max_image_dim = 320;
    cfg.allow_offline_stub = false; /* Fail-closed by default */

    std::string prompt = "Classify the road surface into one of: DRY_TARMAC, WET_ASPHALT, WET_GRAVEL, MUD, ICE.";

    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--server") == 0 && i + 1 < argc) {
            cfg.server_endpoint = argv[++i];
        } else if (std::strcmp(argv[i], "--allow-stub") == 0) {
            cfg.allow_offline_stub = true;
        } else if (std::strcmp(argv[i], "--prompt") == 0 && i + 1 < argc) {
            prompt = argv[++i];
        }
    }

#ifdef __QNXNTO__
    /* Drop root/unneeded abilities for untrusted Tier 2 VLM worker */
    procmgr_ability(0,
        PROCMGR_ADN_NONROOT | PROCMGR_AOP_DENY | PROCMGR_AID_SPAWN,
        PROCMGR_AID_EOL);

    /* Ensure pinned off Core 0 (RT) and Core 1 (Tier 1) */
    unsigned num_cpus = _syspage_ptr->num_cpu;
    if (num_cpus >= 3) {
        unsigned mask = 0;
        for (unsigned c = 2; c < num_cpus && c < 31; ++c) mask |= (1u << c);
        ThreadCtl(_NTO_TCTL_RUNMASK, reinterpret_cast<void*>(static_cast<uintptr_t>(mask)));
    }
#endif

    vlm::VlmPipeline pipeline;
    if (!pipeline.init(cfg)) {
        std::cerr << "[vlm_worker] Failed to initialize VlmPipeline\n";
        return 1;
    }

    vlm::FrameQueue queue(4);
    vlm::Frame f;
    f.frame_id = 1;
    f.width = 64;
    f.height = 64;
    f.channels = 3;
    f.pixels.assign(64u * 64u * 3u, 96u);
    queue.push(std::move(f));

    vlm::Frame popped;
    if (queue.pop(popped)) {
        vlm::VlmResult res = pipeline.process_frame(popped, prompt);
        std::cout << "{\"ok\":" << (res.ok ? "true" : "false")
                  << ",\"caption\":\"" << res.caption
                  << "\",\"latency_ms\":" << res.latency_ms << "}\n";
    }
    return 0;
}
