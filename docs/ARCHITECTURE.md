# `qnx-apex-sdv` Architecture & QNX OS 8.0 Isolation

> **Target:** QNX OS 8.0 (`x86_64` & `aarch64le`)  
> **Timing Caveat:** All timing figures are **Grade C — QEMU Emulated** (software-emulation results only). No hardware WCET benchmarks are claimed; results on real QNX hardware will differ.

---

## 1. 4-Tier Neuro-Symbolic Architecture

`qnx-apex-sdv` separates deterministic 100 Hz vehicle control from System 1 reflex routing and Tier 2 multimodal VLM / ReAct agent reasoning across explicit QNX OS 8.0 CPU-core, scheduling-policy, and IPC boundaries:

![QNX Apex-SDV 4-Tier Cognitive-Deterministic Architecture](assets/apex-sdv-architecture.svg)

| Tier | Process / Service | Core & Policy | Responsibility |
|---|---|---|---|
| **Tier 0** | `vehicle_rm` (`/dev/vehicle/*`), `coolant_pump_drv` | Core `0` · `SCHED_FIFO` prio `50` (`mlockall`) | 100 Hz deterministic C rule engine (`libapex_core`), grip/thermal physics solvers, hard invariant verifier (`INV-LIGHT-01`, `INV-MIRROR-01`, `INV-VEL-01`, `INV-TORQUE-01`), `actuard` bounds/watchdog, and isolated `coolant_pump_drv` supervisor respawn (`51.51 µs` p99 execution, `851.79 µs` p99 cadence deviation, Grade C). |
| **Tier 1** | `laya_router`, `ladecided` (`:8081`), `sim_telemetry` | Core `1` · `SCHED_FIFO` prio `40` / `39` / `38` | Evaluates live telemetry and optional NL driver prompts in a single pass (~33 ms target, Grade C) via deployed **Laya 421M** (`ladecided` `/v1/systemone`) emitting `choice`, `score`, and `noul` primitives. Routine cruising returns `route: "auto"` (0 ReAct steps); anomalies or NL rule requests escalate to `route: "review"`. |
| **Tier 2A** | `vlm_worker`, `llama-server --mmproj` (`:8080`) | AI Cores `2–5` (`0x3C`) · `SCHED_RR` prio `10` | Links `qnx_vlm_pipeline::vlm_core` (`FrameQueue`, `VlmPipeline`, `vlm_ipc.h`) to query QNX's official `llama.cpp` (`0.0.9006-r1`) APK for offline road-surface classification (`DRY_TARMAC`, `WET_GRAVEL`, `MUD`, `ICE`). |
| **Tier 2B** | `apex_agents` (`PitWall`, `WrenchOS`, `TorqueForge`) | AI Cores `2–5` (`0x3C`) · `SCHED_RR` prio `12` | Built on `qnx_agent_runtime::sdk` (`agentd`, `agent-gwd` `PolicyEngine` `DENY > ALLOW`, single-use HMAC `ApprovalVerifier`, SHA-256 `AuditLogger`). Dispatches bounded ReAct loops for AWD/regen tuning, fault healing/respawn, and self-correcting NL-to-100 Hz rule compilation. |

---

## 2. QNX OS 8.0 Primitives & Real-Time Hygiene

Adaptive Partitioning (`aps`) is discontinued in QNX OS 8.0. `qnx-apex-sdv` uses native QNX OS 8.0 deterministic isolation primitives:

- **Core Pinning & Priority Isolation (`on -C` / `on -R` + `ThreadCtl`):**
  - `vehicle_rm` is pinned to Core `0` at `SCHED_FIFO` priority `50` (`on -C 0 -p 50f`) with `mlockall(MCL_CURRENT | MCL_FUTURE)` so Tier 2 CPU storms on AI cores never preempt the 100 Hz loop.
  - `ladecided` (`39f`), `laya_router` (`40f`), and `sim_telemetry` (`38f`) are pinned to Core `1` so heavy VLM inference on Cores `2–5` (`0x3C` on 6-vCPU QEMU, `0x0C` on 4-vCPU QEMU) cannot priority-invert or starve Tier 1 routing.
  - Tier 2 processes (`llama-server`, `vlm_worker`, `apex_agents`) run under `SCHED_RR` (`10r` / `12r`) with `ThreadCtl(_NTO_TCTL_RUNMASK)` reading `_syspage_ptr->num_cpu` dynamically.
- **Resource Managers & Fixed-Priority IPC:**
  - `vehicle_rm` registers `/dev/vehicle/{state,chassis,thermal,rules,events}` using `dispatch_create_channel(chid, DISPATCH_FLAG_NOLOCK)`, `resmgr_attach()`, and `iofunc_func_init()`.
  - Channels decouple the private 100 Hz tick loop (`ChannelCreate(_NTO_CHF_PRIVATE)`) from the resource manager IPC channel (`ChannelCreate(_NTO_CHF_DISCONNECT | _NTO_CHF_COID_DISCONNECT)`) so Tier 2 `devctl()` calls (`DCMD_VEH_SET_CHASSIS`, `DCMD_VEH_SET_LIMP`, `DCMD_VEH_RESPAWN_PUMP`, `DCMD_VEH_DEPLOY_RULE`) never priority-invert the 100 Hz control thread.
  - `DCMD_VEH_RESPAWN_PUMP` signals a dedicated low-priority supervisor thread inside `vehicle_rm` (pinned off Core `0`) rather than calling `posix_spawn()` from the `SCHED_FIFO` `50` tick thread.
- **Logging, Timing & Privilege Drop:**
  - Structured events and faults are emitted via `slog2_register()` / `slog2f()` (`<sys/slog2.h>`) for `WrenchOS` root-cause inspection (`slog2info -w`).
  - Cycle-accurate timestamps use `ClockCycles()` + `SYSPAGE_ENTRY(qtime)->cycles_per_sec` with `__uint128_t` arithmetic.
  - Tier 2 processes drop capabilities via `procmgr_ability()` (`<sys/procmgr.h>`).

---

## 3. End-to-End Dataflow

![QNX Apex-SDV Deployment Topology](assets/apex-sdv-deployment-topology.svg)

1. **100 Hz Control Loop (Tier 0):** Every 10 ms, `vehicle_rm` reads plant state, evaluates active compiled rules in `apex_eval_100hz_tick()` (descending priority, zero malloc, `51.51 µs` p99 execution / `851.79 µs` p99 cadence deviation across 512 ticks, Grade C), and enforces `actuard` physical bounds.
2. **System 1 Reflex Triage (Tier 1):** `laya_router` posts telemetry / NL prompts to `ladecided` (`:8081/v1/systemone`). Routine cruising returns `auto`; wet gravel, thermal/pump faults, or NL rule prompts return `review` with target agent selection.
3. **Cognitive Escalation & Fail-Closed Actuation (Tier 2A → 2B → 0):**
   - **Act 1 (`PitWall`):** `vlm_worker` classifies `road_wet_gravel.rgb` via `llama-server` (`:8080`), then `PitWall` solves grip limits and applies `DCMD_VEH_SET_CHASSIS` (`AWD=50/50`, `regen=35%`).
   - **Act 2 (`WrenchOS`):** On `coolant_pump_drv` `SIGKILL`, `WrenchOS` queries `slog2` + `/dev/vehicle/thermal`, triggers `DCMD_VEH_RESPAWN_PUMP`, and applies `DCMD_VEH_SET_LIMP` (`HVAC<=1.2 kW`).
   - **Act 3 (`TorqueForge`):** Compiles NL driver rules, rejects unsafe `INV-LIGHT-01` proposals, self-corrects, and hot-deploys via `DCMD_VEH_DEPLOY_RULE` to `/dev/vehicle/rules` for deterministic 100 Hz execution.

### Live vs. Simulated Scope

- **Live on QNX OS 8.0 QEMU:** `/dev/vehicle/*` C Resource Manager (`vehicle_rm`), `coolant_pump_drv` crash & `posix_spawn` respawn, `Laya 421M` routing (`ladecided`), `llama-server --mmproj` VLM (`vlm_worker`), `apex_agents`, `slog2`, and `INV-*` checks.
- **Simulated:** Vehicle physics/telemetry stream (`sim_telemetry`), staged RGB road frames (`road_dry_tarmac.rgb` / `road_wet_gravel.rgb`), and the React HUD (`ws://127.0.0.1:9092/apex`).

---

## 4. Composable Submodule Architecture

| Submodule / Package | CMake / Service Target | Role in `qnx-apex-sdv` |
|---|---|---|
| `deps/qnx-vlm-pipeline` | `qnx_vlm_pipeline::vlm_core` | `FrameQueue`, `VlmPipeline` (24-bit BMP + Base64 + CRLF guard), `vlm_ipc.h` → `llama-server --mmproj` |
| `deps/qnx-agent-runtime` | `qnx_agent_runtime::sdk` | `agentd` bounded ReAct loop, `agent-gwd` `PolicyEngine` + `ApprovalVerifier` + `AuditLogger`, `actuard` bounds/watchdog |
| `deps/qnx-decision-inference` | `ladecided` (`:8081`) / `libladecide` | Deployed Laya 421M FP16 ONNX System 1 `choice`/`score`/`noul` router |

---

> **Trademark Notice:** `"QNX"` is a descriptive term only. This project is not affiliated with, sponsored by, or endorsed by BlackBerry Limited or QNX Software Systems.
