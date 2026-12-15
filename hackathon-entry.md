# QNX Apex-SDV: The Self-Healing, Self-Tuning, Natural-Language Programmable SDV on QNX OS 8.0

> **Category:** Automotive & Mobility  
> **Bonus Track:** Best Use of QNX-Specific Technologies  
> **Repository:** https://github.com/KhyatiNinad/qnx-apex-sdv  
> **Demo Video:** https://youtu.be/uT8jsSBdXu0  
> **License:** Apache-2.0
>
> Build & Run Instructions (QNX Version, Target & Toolchain):
> - QNX Version: QNX OS 8.0 / QNX SDP 8.0.0 (`qnx800`)
> - Target: QEMU `x86_64` with KVM (`QSTI` image, 6 vCPUs, 8 GB RAM, SSH `127.0.0.1:2222`; cross-compilation also supports `aarch64le`)
> - Toolchain: QNX SDP 8.0 `qcc` / `q++` (`C11` + `C++17`, `gcc_ntox86_64` / `gcc_ntoaarch64le`), CMake 3.20+ (`CMakePresets.json`), QNX `llama.cpp` (`0.0.9006-r1`) + `onnxruntime` (`1.24.4-r0`) APKs, and Node.js 18+ (Cockpit UI)
> - Quick Build & Run: `git clone --recurse-submodules https://github.com/KhyatiNinad/qnx-apex-sdv && cd qnx-apex-sdv && source ~/qnx800/qnxsdp-env.sh && cmake --preset qnx-x86_64 && cmake --build build-qnx -j`, stage & verify binaries via `bash scripts/verify_qnx_qemu.sh`, start all 4 tiers with `sh /tmp/apex_verify/init_apex_rt.sh` on QNX QEMU, then start `python3 scripts/apex_mock_bridge.py --port 9092` and `cd ui && npm install && npm run dev` (`http://127.0.0.1:5173`). Full steps in [installation-guide.md](installation-guide.md) and [docs/QNX_SETUP.md](docs/QNX_SETUP.md).
>
> **Main Technology Requirement (QNX OS 8.0 Integration):**
> - QNX Products Used & Role: Licensed via QNX Everywhere, cross-compiled with QNX SDP 8.0 (`qcc`/`q++`), running on QNX Neutrino RTOS 8.0 (QSTI QEMU `x86_64` KVM, `aarch64le`-ready). Implements a native QNX Resource Manager (`/dev/vehicle/{state,chassis,thermal,rules,events}`), Neutrino pulses & message passing (`ChannelCreate(_NTO_CHF_PRIVATE)`, `_NTO_CHF_DISCONNECT | _NTO_CHF_COID_DISCONNECT`, `timer_create(CLOCK_MONOTONIC)`, `SIGEV_PULSE_INIT`, `MsgReceivePulse`), real-time scheduling + core pinning (`SCHED_FIFO` `50`/`40`/`38` vs. `SCHED_RR` `10`/`12`, `ThreadCtl(_NTO_TCTL_RUNMASK)`), `ClockCycles()`, `mlockall`, off-core `posix_spawn()`, `slog2` (`slog2info -w`), `procmgr_ability()`, and QNX Ports APKs (`llama.cpp 0.0.9006-r1` + `onnxruntime 1.24.4-r0`).
> - Specific Files & Functions: [`qnx_runtime/vehicle_rm/vehicle_rm.c`](qnx_runtime/vehicle_rm/vehicle_rm.c) (`rt_100hz_thread()`, `pump_supervisor_thread()`, `io_read()`, `io_devctl()`), [`common/src/apex_core.c`](common/src/apex_core.c) (`apex_eval_100hz_tick()`), [`qnx_runtime/coolant_pump_drv/coolant_pump_drv.c`](qnx_runtime/coolant_pump_drv/coolant_pump_drv.c), [`qnx_runtime/laya_router/laya_router.cpp`](qnx_runtime/laya_router/laya_router.cpp), [`qnx_runtime/vlm_worker/vlm_worker.cpp`](qnx_runtime/vlm_worker/vlm_worker.cpp), and [`qnx_runtime/apex_agents/apex_agents.cpp`](qnx_runtime/apex_agents/apex_agents.cpp).
> - Verified Output & Demo Moment: In our demo (`https://youtu.be/uT8jsSBdXu0`, from `0:50` onward), the top-left QNX QEMU terminal shows `uname -a`, `ls -l /dev/vehicle/`, and `pidin` (`vehicle_rm` at `50f` on Core `0`, `laya_router` at `40f` on Core `1`, `vlm_worker`/`apex_agents` at `10r`/`12r`), while `slog2info -w` streams the live `coolant_pump_drv` fault + `WrenchOS` respawn and `/dev/vehicle/rules` reports `exec_p99_us: 51.51` (`512` samples, Grade C).

---

## Inspiration

Software-Defined Vehicles (SDVs) face a structural conflict between AI adaptability and hard real-time safety:

1. **Latency Spikes & Cloud Fragility:** Running multimodal VLMs or ReAct agents on every vehicle control tick destroys real-time determinism and fails in tunnels or rural dead-zones. Yet purely static rules cannot adapt to novel road surfaces, cascading subsystem faults, or plain-language fleet/driver automations.
2. **Opaque Failures & Unsafe Natural-Language Rules:** When a cooling subsystem trips, drivers see a generic warning light while the underlying user-space driver stays dead. Worse, if a driver or fleet manager asks for a custom automation in natural language (*"cut headlights on gravel to save power"*), naive LLM-to-code injection risks violating hard safety invariants.

**QNX Apex-SDV** resolves this on **QNX OS 8.0** by modeling the vehicle as a **4-Tier Cognitive-Deterministic OS** where every AI tier earns its keep and **zero AI runs in the 100 Hz actuation loop**.

![QNX Apex-SDV 4-Tier Cognitive-Deterministic Architecture](https://raw.githubusercontent.com/KhyatiNinad/qnx-apex-sdv/main/docs/assets/apex-sdv-architecture.svg)

---

## Business Value & Real-World Impact

**QNX Apex-SDV** is a self-healing, self-tuning Software-Defined Vehicle (SDV) platform built on QNX OS 8.0 that brings onboard AI adaptability to vehicles without ever slowing down real-time driving control. Routine cruising runs on fast reflex checks, while specialist AI agents step in only when needed to adapt traction to changing roads, recover crashed drivers automatically, or safely turn plain-English requests into verified vehicle rules.

- **Keeps Control Loops Fast & Predictable:** Routine highway driving stays on a lightweight System 1 router (`~33 ms`, Grade C, `0` agent steps), reserving heavier vision and agent reasoning strictly for novel road hazards, faults, or custom rules.
- **Improves Traction & Safety Offline:** Combines onboard road-surface recognition (`WET_GRAVEL`, `MUD`, `ICE`) with deterministic physics to tune AWD torque split (`50/50`) and regen braking (`35%`) with zero cloud connection.
- **Reduces Downtime With Self-Healing Recovery:** Instead of leaving drivers with a generic warning light, `WrenchOS` pinpoints root-cause thermal faults, respawns crashed user-space drivers (`coolant_pump_drv`), and applies safe limp-home power limits (`1.2 kW` HVAC cap).
- **Enables Safe Natural-Language Vehicle Customization:** Translates plain-English fleet or driver rules into verified C state-machine rules—rejecting unsafe requests (`INV-LIGHT-01`) before hot-deploying to a 100 Hz engine measured at **`51.51 µs` p99** rule execution (**Grade C — QEMU Emulated**).

---

## What it does

QNX Apex-SDV runs a continuous **3-Act EV Drive** 100% offline on QNX OS 8.0:

- **Tier 0 (`/dev/vehicle/*` — `vehicle_rm`):** A hard real-time QNX Resource Manager (`SCHED_FIFO` prio 50, dedicated RT core via `ThreadCtl(_NTO_TCTL_RUNMASK)`, `mlockall`) exposing `/dev/vehicle/{state,chassis,thermal,rules,events}`. Executes compiled JSON rules and deterministic grip/thermal physics at **100 Hz** with `actuard` bounds enforcement (`qnx-agent-runtime` SDK).
- **Tier 1 (`laya_router` + `sim_telemetry`):** Evaluates live telemetry via our deployed **Laya 421M** service (`qnx-decision-inference` `ladecided` `/v1/systemone`) using typed primitives (`choice`, `score`, `noul`) and conformal `auto` vs. `review` routing.
- **Tier 2A (`vlm_worker`):** Reuses **`qnx-vlm-pipeline`** (`qnx_vlm_pipeline::vlm_core`: `FrameQueue` + `VlmPipeline`) talking to QNX's official `llama.cpp` (`0.0.9006-r1`) APK (`llama-server --mmproj`) for offline road-surface classification.
- **Tier 2B (`apex_agents` + 3 Sub-Agents):** Built on **`qnx-agent-runtime`** (`qnx_agent_runtime::sdk` policy-gated ReAct loop, `ApprovalVerifier`, `AuditLogger`), dispatching `PitWall`, `WrenchOS`, and `TorqueForge` over structured QNX tool contracts.

### What Is Real vs. Simulated

- **Live on QNX OS 8.0 QEMU:** The `/dev/vehicle/*` C Resource Manager (`vehicle_rm`, `SCHED_FIFO` prio 50 on Core 0), real `coolant_pump_drv` process `SIGKILL` crash and `posix_spawn` respawn (`WrenchOS`), live `Laya 421M` routing (`ladecided` `/v1/systemone`), live `llama-server --mmproj` VLM classification (`vlm_worker`), `slog2` fault telemetry, and C invariant enforcement (`INV-*`).
- **Simulated:** Vehicle kinematics and thermal/slip stream (`sim_telemetry`), pre-staged RGB road-surface camera frames (`road_dry_tarmac.rgb` / `road_wet_gravel.rgb`), and the React HUD digital twin (`ws://127.0.0.1:9092/apex`).

---

## How we built it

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
| `ChannelCreate(_NTO_CHF_PRIVATE)` / `ChannelCreate(_NTO_CHF_DISCONNECT \| _NTO_CHF_COID_DISCONNECT)` | `qnx_runtime/vehicle_rm/` | Decoupled private 100 Hz RT tick channel + disconnect-safe resource manager channel so Tier 2 `devctl` traffic never stalls Tier 0 |
| `timer_create(CLOCK_MONOTONIC)` + `SIGEV_PULSE_INIT` | `qnx_runtime/vehicle_rm/` | Deterministic 100 Hz rule evaluation & physics tick (`51.51 µs` p99 rule execution, `851.79 µs` p99 loop cadence deviation, 512 samples, Grade C) |
| `slog2_register` / `slog2f` + `slog2info` | `vehicle_rm/`, `coolant_pump_drv/`, `apex_agents/` | Structured fault telemetry queried by `WrenchOS` for root-cause diagnosis |
| `procmgr_ability` + `mlockall` | `vlm_worker/`, `apex_agents/`, `vehicle_rm/` | Least-privilege Tier 2 AI isolation and RAM-locked Tier 0 determinism |

---

## Challenges we ran into

* **QNX 8.0 Scheduling Isolation Beyond Discontinued APS:** Early drafts targeted QNX 7.x `aps` partitions, which are discontinued in QNX OS 8.0. We migrated cleanly to `SCHED_FIFO` vs. `SCHED_RR` priority tiers, dynamic `ThreadCtl(_NTO_TCTL_RUNMASK)` core pinning, decoupled tick (`_NTO_CHF_PRIVATE`) and resmgr (`_NTO_CHF_DISCONNECT | _NTO_CHF_COID_DISCONNECT`) channels, and `mlockall()`.
* **Preventing Unsafe Natural-Language Rules:** LLMs will happily generate `headlights_on: false` when asked to "save power." Moving invariant checks (`INV-LIGHT-01`, `INV-MIRROR-01`) into compiled C inside `/dev/vehicle/rules` and returning structured rejection codes lets `TorqueForge` self-correct safely before activation.
* **Composing Three Separate QNX Repos Cleanly:** Integrating `qnx-vlm-pipeline` as a CMake library, `qnx-agent-runtime` as an SDK, and deployed `ladecided` without ABI collisions required strict out-of-process HTTP/IPC boundaries for `llama.cpp` and `onnxruntime`.

---

## Accomplishments that we're proud of

* **Every AI Tier Earns Its Keep:** Clear separation between ~33 ms System 1 (`Laya`, Grade C), on-demand VLM (`qnx-vlm-pipeline`), bounded ReAct sub-agents (`qnx-agent-runtime`), and a deterministic 100 Hz C loop measured at **`51.51 µs` p99** execution / **`851.79 µs` p99** cadence deviation in QNX QEMU (**Grade C — QEMU Emulated**).
* **Live Self-Healing & Self-Correction on QNX 8.0:** Demonstrating both a real user-space driver crash/respawn (`WrenchOS`) and an `INV-LIGHT-01` NL rule rejection + automatic self-correction (`TorqueForge`) in one continuous drive.

---

## What we learned

* **Compile-Time / Deploy-Time AI Beats In-Loop AI:** Having the LLM compile natural-language requests into typed JSON state-machine rules validated by C invariants (`INV-*`) keeps the 100 Hz control loop completely predictable without sacrificing flexibility.
* **Isolate `posix_spawn()` Off the RT Core:** Even when respawning a crashed driver (`coolant_pump_drv`), dispatching `posix_spawn()` to a dedicated low-priority supervisor thread off Core 0 keeps the 100 Hz `SCHED_FIFO` loop uninterrupted.
* **Out-of-Process Boundaries Prevent ABI Collisions:** Keeping QNX's `llama.cpp` and `onnxruntime` APKs behind HTTP/IPC boundaries avoids C++ runtime conflicts across composed repositories.

---

## Built With

- **QNX SDP 8.0** — `resmgr_attach`, `SCHED_FIFO` / `SCHED_RR`, `ThreadCtl(_NTO_TCTL_RUNMASK)`, `timer_create`, `ClockCycles()`, `mlockall`, `slog2`, `posix_spawn`, `procmgr_ability`
- **Composable QNX Repos** — `qnx-vlm-pipeline` (`vlm_core`), `qnx-agent-runtime` (`sdk` + `actuard`), `qnx-decision-inference` (`ladecided` + `Laya 421M`), `qnx-agentic-kit` (`qnx_rt_lint`)
- **QNX `llama.cpp` APK (`0.0.9006-r1`) & `onnxruntime` APK (`1.24.4-r0`)**
- **C11 / C++17 / CMake 3.20** + **React / TypeScript** Cockpit UI (`ws://127.0.0.1:9092/apex`)
- **QEMU `x86_64` (KVM)** — 6 vCPUs, 8 GB RAM (**Grade C — QEMU Emulated**)

---

## What's next for QNX Apex-SDV

* Deploying `vehicle_rm` and `laya_router` onto bare-metal QNX OS 8.0 `aarch64le` (Raspberry Pi 5 / automotive SoC) for hardware-verified timing.
* Bridging `/dev/vehicle/*` to CAN / SocketCAN / vCAN for physical ECU hardware-in-the-loop (HIL) testing.

---

## Disclaimers

* **Timing Methodology:** All latency figures reported in QEMU represent **Grade C — QEMU Emulated** application-level measurements (not bare-metal worst-case execution time or a QNX OS/kernel benchmark).
* **Safety & Prototype Notice:** QNX Apex-SDV is an open-source research and simulation prototype on QNX OS 8.0 QEMU, not a homologated vehicle or safety-certified ECU.
* **Trademark Notice:** `"QNX"` is a descriptive term only. This project is not affiliated with, sponsored by, or endorsed by BlackBerry Limited or QNX Software Systems.
