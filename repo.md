# Repo Layout: `qnx-apex-sdv`

> Standalone repository target: `https://github.com/KhyatiNinad/qnx-apex-sdv`  
> See [docs/QNX_SETUP.md](docs/QNX_SETUP.md) for QNX SDP 8.0, QEMU/KVM, APK, and model setup.  
> See [installation-guide.md](installation-guide.md) for all build, run, and test commands.

---

## 1. Standalone Repo Layout

```text
qnx-apex-sdv/
├── .gitignore
├── CMakeLists.txt                       # Root — links qnx_vlm_pipeline::vlm_core & qnx_agent_runtime::sdk
├── CMakePresets.json                    # host-release, host-asan, qnx-x86_64, qnx-aarch64le
├── LICENSE                              # Apache-2.0
├── NOTICE                               # Third-party & sibling submodule attributions
├── README.md                            # Overview, 4-tier architecture, and doc index
├── cmake/
│   └── qnx-toolchain.cmake              # QNX SDP 8.0 cross-compile toolchain
├── deps/                                # Git submodules (never vendor sibling source inline)
│   ├── qnx-vlm-pipeline/                # → github.com/KhyatiNinad/qnx-vlm-pipeline (VLM library)
│   ├── qnx-agent-runtime/               # → github.com/KhyatiNinad/qnx-agent-runtime (Agent SDK)
│   └── qnx-decision-inference/          # → github.com/KhyatiNinad/qnx-decision-inference (Deployed Laya)
├── common/
│   ├── include/
│   │   ├── apex_vehicle.h               # Shared /dev/vehicle/* structs & DCMD_VEH_* devctl macros
│   │   └── apex_rules.h                 # Compiled 100 Hz rule schema & INV-* verifier codes
│   └── src/
│       ├── apex_core.c                  # Pure 100 Hz rule engine, grip/thermal solvers, rule verifier
│       └── jsmn_rule_parser.c           # Zero-malloc strict JSON rule parser
├── qnx_runtime/
│   ├── vehicle_rm/                      # Tier 0 Resource Manager (/dev/vehicle/*) + actuard bridge
│   ├── coolant_pump_drv/                # Isolated QNX user-space driver (faulted & respawned in Act 2)
│   ├── sim_telemetry/                   # Tier 1 100 Hz EV dynamics & terrain/fault plant simulator
│   ├── laya_router/                     # Tier 1 System 1 client calling deployed Laya (:8081)
│   ├── vlm_worker/                      # Tier 2A VLM adapter linking qnx_vlm_pipeline::vlm_core
│   ├── apex_agents/                     # Tier 2B ReAct Orchestrator + PitWall/WrenchOS/TorqueForge (qnx_agent_runtime::sdk)
│   ├── apex_bridge/                     # WebSocket bridge (:9092/apex) to Cockpit UI
│   └── configs/
│       ├── init_apex_rt.sh              # QNX 8.0 SCHED_FIFO/SCHED_RR + RUNMASK core pinning bootstrap
│       └── apex_policy.yaml             # Signed HMAC tool policy for PitWall, WrenchOS, TorqueForge
├── ui/                                  # Host React + TypeScript + Vite Cockpit Dashboard
│   ├── package.json
│   ├── vite.config.ts
│   └── src/
│       ├── App.tsx
│       └── components/
│           └── ApexSdvCockpit.tsx
├── scripts/
│   ├── apex_mock_bridge.py              # Offline-only (--offline-mock) WS simulator for host UI preview
│   └── intro_outro_slides.html          # 1920x1080 animated HTML intro/outro deck for demo video
├── tests/
│   ├── unit/                            # Host + QNX unit tests (apex_core, INV-* verifier, rule parser)
│   ├── integration/                     # /dev/vehicle/* devctl, Laya/VLM/Agent SDK wiring tests
│   └── fault_injection/                 # Coolant pump SIGKILL + respawn, AI-core CPU storm, unsafe NL suite
├── docs/
│   ├── assets/                          # Architecture & UI/bridge flow SVGs
│   ├── ARCHITECTURE.md                  # 4-tier architecture, QNX OS 8.0 primitives & dataflow
│   ├── DEVELOPER_GUIDE.md               # File roles, Cockpit UI <-> WS bridge & demo commands
│   └── QNX_SETUP.md                     # Self-contained WSL2 + QNX SDP 8.0 + QEMU/KVM & model setup
└── submissions/
    ├── images/                          # 6 submission images per submission-images.md
    └── video/                           # 2:55 1080p60 demo video per demo-video.md
```

---

## 2. Submodule, APK & Model Licence Matrix

| Component | Source / Version | Licence | How Consumed |
|---|---|---|---|
| `qnx-vlm-pipeline` | `github.com/KhyatiNinad/qnx-vlm-pipeline` | Apache-2.0 | Git submodule (`deps/qnx-vlm-pipeline`), linked as `qnx_vlm_pipeline::vlm_core` |
| `qnx-agent-runtime` | `github.com/KhyatiNinad/qnx-agent-runtime` | Apache-2.0 | Git submodule (`deps/qnx-agent-runtime`), linked as `qnx_agent_runtime::sdk` |
| `qnx-decision-inference` (Laya) | `github.com/KhyatiNinad/qnx-decision-inference` | Apache-2.0 | Deployed `ladecided` `/v1/systemone` (`:8081`) / `libladecide` |
| `llama.cpp` | QNX APK `0.0.9006-r1` | MIT | `pkgin install llama.cpp` (`llama-server --mmproj` on `:8080`) |
| `onnxruntime` | QNX APK `1.24.4-r0` | MIT | `pkgin install onnxruntime` (via `ladecided` / `ort_c_worker`) |
| `Qwen3.5-2B-UD-Q4_K_XL.gguf` + `mmproj-F16.gguf` | `unsloth/Qwen3.5-2B-GGUF` | Apache-2.0 | Downloaded to `/data/models/` on target (never committed) |
| `Laya 421M FP16` | `onnx-community/laya-typed-decisions-ONNX` | Apache-2.0 | Downloaded to `/data/models/` on target (never committed) |
