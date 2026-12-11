# Phase-Wise Implementation Plan — QNX Apex-SDV (`qnx-apex-sdv`)

> **Repository:** `https://github.com/KhyatiNinad/qnx-apex-sdv`  
> **Source Spec:** [`../IMPLEMENTATION-PLAN-AGENT-RUNTIME-QNX-APEX-SDV.md`](../IMPLEMENTATION-PLAN-AGENT-RUNTIME-QNX-APEX-SDV.md)  
> **Timing Caveat:** All QNX QEMU measurements are **Grade C — QEMU Emulated** (relative only).

---

## 1. Architectural Alignment & QNX OS 8.0 API Hygiene

Before writing code, the draft LLD in `IMPLEMENTATION-PLAN-AGENT-RUNTIME-QNX-APEX-SDV.md` is updated to **strictly use current QNX OS 8.0 APIs** and **compose our existing QNX repositories** rather than re-implementing them:

| Area | Draft LLD Item | QNX 8.0 & Ecosystem Resolution |
|---|---|---|
| **VLM Vision (Tier 2A)** | Custom `vlm_worker` HTTP wrapper | **Reuse `deps/qnx-vlm-pipeline` as a library (`qnx_vlm_pipeline::vlm_core`):** Use `FrameQueue`, `VlmPipeline` (24-bit BMP + Base64 + CRLF injection guard + fail-closed `VLM_SERVER_ERROR:*`), and `vlm_ipc.h` talking to the official QNX `llama.cpp` (`0.0.9006-r1`) APK `llama-server --mmproj`. Never compile `llama.cpp` from source. |
| **Agent Runtime & Safety (Tier 2B + Tier 0)** | Standalone `react_orchestrator.py` without policy gating | **Reuse `deps/qnx-agent-runtime` as the SDK (`qnx_agent_runtime::sdk`):** Use `agentd` bounded ReAct loop & 4096-byte `ContextBuilder`, `agent-gwd` fail-closed `PolicyEngine` (`DENY > ALLOW`), single-use HMAC `ApprovalVerifier`, SHA-256 hash-chained `AuditLogger`, and `actuard` (`Checker`, `ModeMachine`, `Watchdog`) for Tier 0 actuation bounds. |
| **System 1 Router (Tier 1)** | Custom `laya_router.py` stub | **Use deployed Laya (`qnx-decision-inference`):** Query the deployed `ladecided` service (`http://127.0.0.1:8081/v1/systemone`, Laya 421M FP16 on `onnxruntime 1.24.4-r0` APK) or link `libladecide` + `ort_c_worker` for calibrated ~33 ms `choice`/`score`/`noul` primitives and conformal `auto` vs. `review` routing. **Pin `ladecided` to Core `1` at `SCHED_FIFO` prio `39`** (`on -C 1 -p 39f`) so a VLM CPU storm on the AI cores cannot starve `ladecided` and stall `laya_router` (`SCHED_FIFO` prio `40`, Core `1`). |
| **CPU & Priority Isolation** | QNX 7.x Adaptive Partitioning (`aps` / `aps_safety` / `aps_ai`) | **QNX 8.0 Native RT Isolation:** `aps` is discontinued in QNX OS 8.0. Replace `aps create` with **`SCHED_FIFO`** (Tier 0 `vehicle_rm` prio `50` on Core `0`; Tier 1 `laya_router` prio `40`, `ladecided` prio `39`, `sim_telemetry` prio `38` on Core `1`) vs. **`SCHED_RR`** (Tier 2 `vlm_worker` / `apex_agents` / `llama-server` prio `12`/`10`), paired with **dynamic `ThreadCtl(_NTO_TCTL_RUNMASK)`** (reading `_syspage_ptr->num_cpu`) and **explicit `on -R <hex_mask>`** in `init_apex_rt.sh` (e.g., `on -R 0x3C` on 6-vCPU QEMU or `on -R 0x0C` on 4-vCPU QEMU) when launching `llama-server`, `vlm_worker`, and `apex_agents` so Tier 2 workloads never migrate onto Core `0` (`vehicle_rm`). |
| **Resource Managers & IPC** | Generic `/dev/vehicle/*` nodes | Use QNX 8.0 `dispatch_create_channel(chid, DISPATCH_FLAG_NOLOCK)` / `resmgr_attach()` / `iofunc_func_init()`, custom `devctl()` (`DCMD_VEH_SET_CHASSIS`, `DCMD_VEH_SET_LIMP`, `DCMD_VEH_RESPAWN_PUMP`, `DCMD_VEH_DEPLOY_RULE`), and `ChannelCreate(_NTO_CHF_FIXED_PRIORITY \| _NTO_CHF_DISCONNECT \| _NTO_CHF_COID_DISCONNECT)` so Tier 2 `devctl` calls never priority-invert Tier 0's 100 Hz tick thread. |
| **Logging & Timing** | Legacy `slogger2` / raw `ClockCycles()` | Use **`slog2_register()` / `slog2f()`** (`<sys/slog2.h>`) for `WrenchOS` root-cause queries (`slog2info`) and `ClockCycles()` + `SYSPAGE_ENTRY(qtime)->cycles_per_sec` with **`__uint128_t`** arithmetic. |
| **Privilege Dropping** | Unconstrained Tier 2 processes | Drop privileges in Tier 2 processes via **`procmgr_ability()`** (`<sys/procmgr.h>`) and lock Tier 0 pages with **`mlockall(MCL_CURRENT \| MCL_FUTURE)`**. |
| **Cockpit Bridge** | Overlapping WS servers | `apex_bridge` (QNX native or host WS relay on `:9092/apex`) streams live `/dev/vehicle/*` + Laya + ReAct + 100 Hz rule telemetry to `ui/` (`ApexSdvCockpit.tsx`), with a clean `--offline-mock` mode for host UI preview without QEMU. |

---

## 2. Phase-Wise Implementation Plan

### Phase 0 — Repository Bootstrap & Submodule/SDK Wiring
**Goal:** Establish `entry-07-qnx-apex-sdv` CMake skeleton and wire `qnx-vlm-pipeline`, `qnx-agent-runtime`, and `qnx-decision-inference` (Laya).
- **Deliverables:**
  - `CMakeLists.txt`, `CMakePresets.json` (`host-release`, `host-asan`, `qnx-x86_64`, `qnx-aarch64le`), `cmake/qnx-toolchain.cmake`.
  - Git submodules under `deps/`: `deps/qnx-vlm-pipeline`, `deps/qnx-agent-runtime`, and `deps/qnx-decision-inference` (or `find_package(qnx_vlm_pipeline)` + `find_package(qnx_agent_runtime)` SDK targets).
  - `qnx_runtime/configs/apex_policy.yaml` (signed HMAC policy for `PitWall`, `WrenchOS`, `TorqueForge` tools) and `qnx_runtime/configs/init_apex_rt.sh`.
- **Exit Criteria:** `cmake --preset host-release` configures cleanly with `qnx_vlm_pipeline::vlm_core` and `qnx_agent_runtime::sdk` resolved.

### Phase 1 — Pure C Deterministic Core (`libapex_core`) & 100 Hz Rule Verifier
**Goal:** Build and test the zero-AI, zero-malloc 100 Hz vehicle physics, rule engine, and invariant verifier.
- **Deliverables:**
  - `common/include/apex_vehicle.h` (`apex_chassis_cmd_t`, `apex_limp_cmd_t`, `apex_rule_deploy_t`, `DCMD_VEH_*` macros).
  - `common/src/jsmn_rule_parser.c` (strict JSON state-machine rule parser rejecting `NaN`/`Inf` and oversize payloads).
  - `common/src/apex_core.c`:
    - Surface grip ceiling ($\mu_{eff}$) & deterministic `solve_chassis_dynamics()` (AWD torque split + regen cap).
    - Deterministic `solve_thermal_envelope()` ($\Delta T_{crit} = 105^\circ\text{C} - T_{inv}$, time-to-derate, safe limp range).
    - `verify_rule_candidate()` enforcing `INV-LIGHT-01`, `INV-MIRROR-01`, `INV-VEL-01`, `INV-TORQUE-01` with structured `violation_code` + `reason` feedback.
    - `apex_eval_100hz_tick()` evaluating active compiled rules by priority descending with `0.0 ms` AI inference.
  - `tests/unit/` covering `TC-01`–`TC-06` core math, invariant rejections, and zero-malloc ASan checks.
- **Exit Criteria:** `ctest --test-dir build-host` passes 100% under `host-asan`.

### Phase 2 — Tier 0 QNX 8.0 `/dev/vehicle/*` Resource Manager & Simulated Plant
**Goal:** Implement native QNX 8.0 Resource Managers, `actuard` bounds integration, driver respawn, and 100 Hz plant simulation.
- **Deliverables:**
  - `qnx_runtime/vehicle_rm/`: Registers `/dev/vehicle/{state,chassis,thermal,rules,events}` (`resmgr_attach`), runs dedicated 100 Hz `SCHED_FIFO` prio 50 thread on Core `0` (`mlockall`, `_NTO_CHF_FIXED_PRIORITY`), integrates `qnx-agent-runtime` `actuard` `Checker`/`ModeMachine`, and logs events via `slog2f()`. For `DCMD_VEH_RESPAWN_PUMP`, **never call `posix_spawn()` inside the `SCHED_FIFO` prio 50 control thread** (process creation allocates memory and blocks); instead, the `devctl()` handler signals a **dedicated low-priority supervisor thread inside `vehicle_rm` (pinned off Core `0`)** to respawn `coolant_pump_drv`, keeping the 100 Hz tick loop strictly zero-malloc and non-blocking.
  - `qnx_runtime/sim_telemetry/`: 100 Hz EV dynamics & fault/terrain simulator (`DRY_TARMAC`, `WET_GRAVEL`, coolant pump fault injection, thermal climb) feeding `/dev/vehicle/state` (`SCHED_FIFO` prio 38, Core `1`).
  - `qnx_runtime/coolant_pump_drv/`: Minimal isolated QNX user-space driver process that can be faulted/killed (`SIGKILL`) in Act 2 and respawned cleanly by `WrenchOS`.
- **Exit Criteria:** Cross-compiles with `cmake --preset qnx-x86_64`; `/dev/vehicle/*` nodes mount on QNX QEMU and pass `devctl()` + `slog2info` + driver respawn integration tests.

### Phase 3 — Tier 1 Deployed Laya Router, Tier 2A `qnx-vlm-pipeline`, & Tier 2B `qnx-agent-runtime` Sub-Agents
**Goal:** Wire the three AI tiers together with strict QNX RT isolation and policy mediation.
- **Deliverables:**
  - `qnx_runtime/laya_router/`: Tier 1 System 1 client (`SCHED_FIFO` prio 40, Core `1`) calling deployed **Laya 421M** (`ladecided` `/v1/systemone` at `:8081`, pinned to Core `1` at `SCHED_FIFO` prio `39` so AI-core storms cannot starve Laya) to emit `driving_regime` (`choice`), `fault_severity` (`score`), and `grip_margin_ratio` (`noul`) with conformal `auto` vs. `review` routing.
  - `qnx_runtime/vlm_worker/`: Tier 2A service (`SCHED_RR` prio 10, pinned to AI cores via `on -R 0x3C` / `0x0C` and `ThreadCtl(_NTO_TCTL_RUNMASK)`, `procmgr_ability` restricted) linking **`qnx_vlm_pipeline::vlm_core`** (`FrameQueue` + `VlmPipeline`) to query `llama-server --mmproj` (`:8080`, also pinned via `on -R`) for road-surface classification.
  - `qnx_runtime/apex_agents/`: Tier 2B ReAct Orchestrator (`SCHED_RR` prio 12, pinned to AI cores via `on -R 0x3C` / `0x0C`) built on **`qnx_agent_runtime::sdk`** (`agentd` + `agent-gwd` policy gate + HMAC `ApprovalVerifier` + SHA-256 `AuditLogger`), implementing the 3 sub-agents and QNX tool contracts:
    - `PitWall` (`read_vehicle_node`, `query_vlm_surface`, `solve_chassis_dynamics`, `apply_chassis_tuning`)
    - `WrenchOS` (`read_vehicle_node`, `query_slog2_logs`, `solve_thermal_envelope`, `respawn_qnx_subsystem`, `apply_limp_profile`)
    - `TorqueForge` (`read_vehicle_node`, `compile_and_verify_rule` with automatic `INV-LIGHT-01` self-correction loop)
- **Exit Criteria:** All 3 acts execute end-to-end on QNX QEMU with real `ladecided`, `llama-server`, and `/dev/vehicle/*` `devctl()` calls, surviving a 100% CPU storm on AI cores without missing 100 Hz ticks.

### Phase 4 — EV Cockpit Dashboard (`ui/`), WS Bridge & Intro/Outro Slides
**Goal:** Build the React + TypeScript EV Cockpit and 80/20 presentation assets.
- **Deliverables:**
  - `ui/`: Vite + React + TypeScript app implementing `ApexSdvCockpit.tsx` (3-column layout: Laya System 1 Router, QNX ReAct Sub-Agent Traces, TorqueForge 100 Hz Compiled Rules) connected via WebSocket (`ws://127.0.0.1:9092/apex`) to QNX QEMU, plus `--offline-mock` mode for local preview.
  - `scripts/intro_outro_slides.html`: Enhanced 1920×1080 animated HTML intro/outro deck (extending the `entry-04` glassmorphic aesthetic) for the 3-minute demo.
- **Exit Criteria:** `ui/` builds cleanly (`npm run build`) and drives all 3 acts smoothly in both local sim mode and live QNX QEMU mode.

### Phase 5 — Verification (`TC-01`–`TC-06`), Media Capture & Submission Packaging
**Goal:** Run the full verification matrix on QNX QEMU, capture 6 submission images + 2:55 demo video, and push to `https://github.com/KhyatiNinad/qnx-apex-sdv`.
- **Deliverables:**
  - Verified logs for `TC-01`–`TC-06` and NFR latency measurements (**Grade C — QEMU Emulated**).
  - 6 screenshots/diagrams in `submissions/images/` per [`submission-images.md`](submission-images.md).
  - Final `2:55` 1080p60 demo video in `submissions/video/` per [`demo-video.md`](demo-video.md).
- **Exit Criteria:** Clean-room clone & build check passes; all submission assets complete.
