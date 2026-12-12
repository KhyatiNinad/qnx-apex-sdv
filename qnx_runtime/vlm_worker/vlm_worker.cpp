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
#include <fstream>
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
    cfg.max_tokens = 8;
    cfg.max_image_dim = 320;
    cfg.allow_offline_stub = false; /* Fail-closed by default */

    std::string prompt = "Describe the road surface texture in 4 words.";
    std::string scene = "DRY_TARMAC";
    std::string image_rgb_path;

    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--server") == 0 && i + 1 < argc) {
            cfg.server_endpoint = argv[++i];
        } else if (std::strcmp(argv[i], "--allow-stub") == 0) {
            cfg.allow_offline_stub = true;
        } else if (std::strcmp(argv[i], "--scene") == 0 && i + 1 < argc) {
            scene = argv[++i];
        } else if (std::strcmp(argv[i], "--image-rgb") == 0 && i + 1 < argc) {
            image_rgb_path = argv[++i];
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
    bool loaded_rgb = false;
    if (!image_rgb_path.empty()) {
        std::ifstream ifs(image_rgb_path, std::ios::binary);
        if (ifs) {
            std::vector<uint8_t> raw(160u * 120u * 3u);
            if (ifs.read(reinterpret_cast<char*>(raw.data()), static_cast<std::streamsize>(raw.size()))) {
                f.width = 160;
                f.height = 120;
                f.channels = 3;
                f.pixels = std::move(raw);
                loaded_rgb = true;
            }
        }
    }
    if (!loaded_rgb) {
    f.width = 96;
    f.height = 96;
    f.channels = 3;
    f.pixels.resize(96u * 96u * 3u);
    const bool wet_gravel = (scene == "WET_GRAVEL") || (scene == "MUD");
    for (int y = 0; y < 96; ++y) {
        for (int x = 0; x < 96; ++x) {
            const size_t idx = (static_cast<size_t>(y) * 96u + static_cast<size_t>(x)) * 3u;
            uint8_t r = 38, g = 42, b = 48;
            if (y < 22) {
                /* Overcast sky */
                r = 140; g = 158; b = 175;
            } else {
                const int dx = x - 48;
                const int half_w = 8 + (y - 22) * 38 / 74;
                if (dx > -half_w && dx < half_w) {
                    if (wet_gravel) {
                        /* High-contrast brown/tan wet gravel pebbles + reflective water puddles */
                        const unsigned h = static_cast<unsigned>((x * 73 + y * 139) ^ (x * y));
                        r = static_cast<uint8_t>(138 + (h % 55));
                        g = static_cast<uint8_t>(108 + (h % 45));
                        b = static_cast<uint8_t>(74 + ((h >> 2) % 35));
                        if ((h % 11u) == 0u) { r = 120; g = 195; b = 235; } /* puddle glint */
                    } else {
                        /* Smooth dark dry tarmac + crisp white center lane */
                        r = 42; g = 46; b = 52;
                        if (dx >= -1 && dx <= 1 && ((y / 8) % 2 == 0)) {
                            r = 235; g = 235; b = 225;
                        }
                    }
                } else {
                    /* Green roadside shoulder */
                    r = 42; g = 88; b = 46;
                }
            }
            f.pixels[idx + 0] = r;
            f.pixels[idx + 1] = g;
            f.pixels[idx + 2] = b;
        }
    }
    }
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
