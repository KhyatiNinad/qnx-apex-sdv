# QNX Apex-SDV: The Self-Healing, Self-Tuning, Natural-Language Programmable SDV on QNX OS 8.0

> **Category:** Automotive & Mobility  
> **Bonus Track:** Best Use of QNX-Specific Technologies  
> **Repository:** https://github.com/KhyatiNinad/qnx-apex-sdv  
> **License:** Apache-2.0

---

## Inspiration: Solving the SDV Intelligence vs. Determinism Tension

Software-Defined Vehicles (SDVs) face a structural conflict between AI adaptability and hard real-time safety:

1. **Latency Spikes & Cloud Fragility:** Running multimodal VLMs or ReAct agents on every vehicle control tick destroys real-time determinism and fails in tunnels or rural dead-zones. Yet purely static rules cannot adapt to novel road surfaces, cascading subsystem faults, or plain-language fleet/driver automations.
2. **Opaque Failures & Unsafe Natural-Language Rules:** When a cooling subsystem trips, drivers see a generic warning light while the underlying user-space driver stays dead. Worse, if a driver or fleet manager asks for a custom automation in natural language (*"cut headlights on gravel to save power"*), naive LLM-to-code injection risks violating hard safety invariants.

**QNX Apex-SDV** resolves this on **QNX OS 8.0** by modeling the vehicle as a **4-Tier Cognitive-Deterministic OS** where every AI tier earns its keep and **zero AI runs in the 100 Hz actuation loop**.

![QNX Apex-SDV 4-Tier Cognitive-Deterministic Architecture](docs/assets/apex-sdv-architecture.svg)

---

## Business Value & Real-World Impact

1. **Calibrated System 1 Reflexes (~33 ms, Grade C) vs. Escalated Reasoning:** Routine highway cruising stays in **Laya** `route: "auto"` (0 ReAct steps). Only novel terrain, elevated fault scores, or natural-language requests escalate to `route: "review"`.
2. **Adaptive AWD & Regen Dynamics (`PitWall`):** Combines local VLM road-surface perception (`WET_GRAVEL`, `MUD`, `ICE`) with deterministic grip and weight-transfer equations to tune torque split (`50/50`) and regen braking (`35%`) without cloud connectivity.
3. **Self-Healing Subsystem Recovery (`WrenchOS`):** Distinguishes root causes from downstream thermal symptoms by inspecting `/dev/vehicle/thermal` and `slog2`, respawns crashed QNX user-space drivers (`coolant_pump_drv`), and applies bounded limp-home profiles (`1.2 kW` HVAC cap).
4. **Safe Natural-Language Programmability (`TorqueForge`):** Compiles plain-language requests into typed JSON state-machine rules validated against hard safety invariants (`INV-LIGHT-01`, `INV-MIRROR-01`, `INV-VEL-01`, `INV-TORQUE-01`). Rejected rules self-correct and hot-deploy to the 100 Hz C engine with **0.0 ms runtime AI latency**.

---

## What It Does

QNX Apex-SDV runs a continuous **3-Act EV Drive** 100% offline on QNX OS 8.0:

- **Tier 0 (`/dev/vehicle/*` — `vehicle_rm`):** A hard real-time QNX Resource Manager (`SCHED_FIFO` prio 50, dedicated RT core via `ThreadCtl(_NTO_TCTL_RUNMASK)`, `mlockall`) exposing `/dev/vehicle/{state,chassis,thermal,rules,events}`. Executes compiled JSON rules and deterministic grip/thermal physics at **100 Hz** with `actuard` bounds enforcement (`qnx-agent-runtime` SDK).
- **Tier 1 (`laya_router` + `sim_telemetry`):** Evaluates live telemetry via our deployed **Laya 421M** service (`qnx-decision-inference` `ladecided` `/v1/systemone`) using typed primitives (`choice`, `score`, `noul`) and conformal `auto` vs. `review` routing.
- **Tier 2A (`vlm_worker`):** Reuses **`qnx-vlm-pipeline`** (`qnx_vlm_pipeline::vlm_core`: `FrameQueue` + `VlmPipeline`) talking to QNX's official `llama.cpp` (`0.0.9006-r1`) APK (`llama-server --mmproj`) for offline road-surface classification.
- **Tier 2B (`apex_agents` + 3 Sub-Agents):** Built on **`qnx-agent-runtime`** (`qnx_agent_runtime::sdk` policy-gated ReAct loop, `ApprovalVerifier`, `AuditLogger`), dispatching `PitWall`, `WrenchOS`, and `TorqueForge` over structured QNX tool contracts.

---

## How We Built It

Rather than building monolithic demo glue, `qnx-apex-sdv` composes our modular QNX OS 8.0 stack:

- **[`qnx-vlm-pipeline`](https://github.com/KhyatiNinad/qnx-vlm-pipeline) (Library):** Linked via `qnx_vlm_pipeline::vlm_core` for bounded `FrameQueue`, 24-bit BMP/Base64 `VlmPipeline`, and hardened HTTP transport to `llama-server --mmproj`.
- **[`qnx-agent-runtime`](https://github.com/KhyatiNinad/qnx-agent-runtime) (SDK):** Linked via `qnx_agent_runtime::sdk` for policy-gated ReAct execution (`agentd` + `agent-gwd`), single-use HMAC `ApprovalVerifier`, SHA-256 `AuditLogger`, and `actuard` safety bounds.
- **[`qnx-decision-inference`](https://github.com/KhyatiNinad/qnx-decision-inference) (Deployed Laya):** Deployed `ladecided` (`/v1/systemone`) / `libladecide` running Laya 421M FP16 on QNX's `onnxruntime` (`1.24.4-r0`) APK.
- **[`qnx-agentic-kit`](https://github.com/KhyatiNinad/qnx-agentic-kit):** Used for QNX 8.0 API grounding, `qnx_rt_lint` (R01–R09) verification, and cross-compile/QEMU checks.
- **QNX Apex-SDV Cockpit (`ui/`):** React + TypeScript HUD cockpit (`ApexSdvCockpit.tsx`) streaming live telemetry over WebSocket (`ws://127.0.0.1:9092/apex`).

---

## QNX OS 8.0 Native Architecture Map

| QNX OS 8.0 Primitive | Implementation Location | Engineering Role |
|---|---|---|
| `resmgr_attach`, `dispatch_create_channel`, `iofunc_func_init` | `qnx_runtime/vehicle_rm/` | Native `/dev/vehicle/{state,chassis,thermal,rules,events}` Resource Managers with `DCMD_VEH_*` `devctl()` contracts |
| `SCHED_FIFO` / `SCHED_RR` + `ThreadCtl(_NTO_TCTL_RUNMASK)` | `qnx_runtime/configs/init_apex_rt.sh`, `vehicle_rm/`, `vlm_worker/` | Deterministic priority preemption and physical CPU core isolation (RT Core 0 vs. Tier 1 Core 1 vs. AI Cores 2–5) |
| `ChannelCreate(_NTO_CHF_FIXED_PRIORITY \| _NTO_CHF_DISCONNECT \| _NTO_CHF_COID_DISCONNECT)` | `qnx_runtime/vehicle_rm/` | Prevents Tier 2 `devctl` calls from priority-inverting Tier 0's 100 Hz control loop |
| `timer_create(CLOCK_MONOTONIC)` + `SIGEV_PULSE_INIT` | `qnx_runtime/vehicle_rm/` | Deterministic 100 Hz rule evaluation & physics tick (`0.0 ms` runtime AI) |
| `slog2_register` / `slog2f` + `slog2info` | `vehicle_rm/`, `coolant_pump_drv/`, `apex_agents/` | Structured fault telemetry queried by `WrenchOS` for root-cause diagnosis |
| `procmgr_ability` + `mlockall` | `vlm_worker/`, `apex_agents/`, `vehicle_rm/` | Least-privilege Tier 2 AI isolation and RAM-locked Tier 0 determinism |

---

## Challenges We Ran Into

* **QNX 8.0 Scheduling Isolation Beyond Discontinued APS:** Early drafts targeted QNX 7.x `aps` partitions, which are discontinued in QNX OS 8.0. We migrated cleanly to `SCHED_FIFO` vs. `SCHED_RR` priority tiers, dynamic `ThreadCtl(_NTO_TCTL_RUNMASK)` core pinning, `_NTO_CHF_FIXED_PRIORITY` channels, and `mlockall()`.
* **Preventing Unsafe Natural-Language Rules:** LLMs will happily generate `headlights_on: false` when asked to "save power." Moving invariant checks (`INV-LIGHT-01`, `INV-MIRROR-01`) into compiled C inside `/dev/vehicle/rules` and returning structured rejection codes lets `TorqueForge` self-correct safely before activation.
* **Composing Three Separate QNX Repos Cleanly:** Integrating `qnx-vlm-pipeline` as a CMake library, `qnx-agent-runtime` as an SDK, and deployed `ladecided` without ABI collisions required strict out-of-process HTTP/IPC boundaries for `llama.cpp` and `onnxruntime`.

---

## Accomplishments We're Proud Of

* **Every AI Tier Earns Its Keep:** Clear separation between ~33 ms System 1 (`Laya`, Grade C), on-demand VLM (`qnx-vlm-pipeline`), bounded ReAct sub-agents (`qnx-agent-runtime`), and 0.0 ms AI 100 Hz C execution.
* **Live Self-Healing & Self-Correction on QNX 8.0:** Demonstrating both a real user-space driver crash/respawn (`WrenchOS`) and an `INV-LIGHT-01` NL rule rejection + automatic self-correction (`TorqueForge`) in one continuous drive.

---

## What's Next

* Deploying `vehicle_rm` and `laya_router` onto bare-metal QNX OS 8.0 `aarch64le` (Raspberry Pi 5 / automotive SoC) for hardware-verified timing.
* Bridging `/dev/vehicle/*` to CAN / SocketCAN / vCAN for physical ECU hardware-in-the-loop (HIL) testing.

---

## Disclaimers

* **Timing Methodology:** All latency figures reported in QEMU represent **Grade C — QEMU Emulated** software-emulation measurements, not bare-metal worst-case execution time (WCET).
* **Safety & Prototype Notice:** QNX Apex-SDV is an open-source research and simulation prototype on QNX OS 8.0 QEMU, not a homologated vehicle or safety-certified ECU.
* **Trademark Notice:** `"QNX"` is a descriptive term only. This project is not affiliated with, sponsored by, or endorsed by BlackBerry Limited or QNX Software Systems.
