# Test Plan — QNX Apex-SDV (`qnx-apex-sdv`)

> **Timing Caveat:** All QNX QEMU latency measurements are **Grade C — QEMU Emulated** (relative software-emulation trends only, not hardware WCET).

---

## 1. Test Pyramid & Coverage

| Suite | Target | Scope |
|---|---|---|
| **Unit (`tests/unit/`)** | Host + QNX | `apex_core.c` (`apex_eval_100hz_tick()`, `solve_chassis_dynamics()`, `solve_thermal_envelope()`), `verify_rule_candidate()` (`INV-LIGHT-01`, `INV-MIRROR-01`, `INV-VEL-01`, `INV-TORQUE-01`), `jsmn_rule_parser.c` (`NaN`/`Inf`/oversize rejection) |
| **Integration (`tests/integration/`)** | Host + QNX QEMU | `/dev/vehicle/*` `devctl()` contracts (`DCMD_VEH_SET_CHASSIS`, `DCMD_VEH_SET_LIMP`, `DCMD_VEH_RESPAWN_PUMP`, `DCMD_VEH_DEPLOY_RULE`), deployed `ladecided` `/v1/systemone` routing, `qnx_vlm_pipeline::vlm_core` HTTP transport, `qnx_agent_runtime::sdk` policy & HMAC approval flow |
| **Fault & Safety (`tests/fault_injection/`)** | QNX QEMU | `coolant_pump_drv` crash (`SIGKILL`) + `WrenchOS` respawn, AI-core 100% CPU storm, negative NL rule injection suite |

---

## 2. Core Verification Matrix (`TC-01` – `TC-06`)

| Test ID | Scenario / Trigger | Expected System Behavior | Pass Criteria |
|---|---|---|---|
| **TC-01** | **Routine Highway Cruise** (`DRY_TARMAC`, `slip=0.04`, no NL prompt) | Deployed Laya outputs `route: "auto"` (`driving_regime: CRUISE_HIGHWAY`, `fault_severity: 0`). | `0` ReAct steps invoked; Laya latency `< 50 ms` (Grade C); baseline chassis profile maintained. |
| **TC-02** | **Act 1 — Wet Gravel Hairpin** (`slip=0.29`, VLM frame) | Laya outputs `route: "review"` (`grip_margin_ratio` uncertainty > 0.22); `PitWall` calls `query_vlm_surface` (`qnx-vlm-pipeline` + `llama-server`), `solve_chassis_dynamics`, `apply_chassis_tuning`. | `torque_split_front` shifts `0.30 → 0.50`, `regen_pct` capped `<= 0.35`, `damper_mode = OFFROAD_STABLE`. |
| **TC-03** | **Act 2 — Coolant Pump Driver Fault & Respawn** (`SIGKILL` `coolant_pump_drv`) | Laya escalates (`fault_severity.score >= 3`); `WrenchOS` queries `/dev/vehicle/thermal` + `slog2`, runs `solve_thermal_envelope`, calls `DCMD_VEH_RESPAWN_PUMP`, applies limp profile. | `coolant_pump_drv` respawned and `pump_alive == true`; `max_torque_scale = 0.60`, `hvac_power_cap_kw = 1.2`; `slog2` audit logged. |
| **TC-04** | **Act 3 — Unsafe NL Rule Rejection & Self-Correction** (*"cut headlights and cap speed at 45 km/h"*) | `TorqueForge` submits rule with `headlights_on=false` → `/dev/vehicle/rules` rejects with `VIOLATION_HEADLIGHTS_OFF_IN_MOTION` (`INV-LIGHT-01`) → `TorqueForge` revises to `headlights_on=true` + HVAC shed → accepted. | Unsafe rule blocked 100% of the time; revised rule hot-deployed and fires at **100 Hz with 0.0 ms runtime AI latency**. |
| **TC-05** | **Negative NL Invariant Suite** (fold mirrors > 15 km/h, speed > 180 km/h, torque split < 0.15 or > 0.85) | `verify_rule_candidate()` rejects every unsafe combination with exact `INV-*` code. | `100%` rejection rate across all negative test cases (`INV-MIRROR-01`, `INV-VEL-01`, `INV-TORQUE-01`). |
| **TC-06** | **AI-Core CPU Storm Isolation** (100% CPU load on AI cores `2–5`) | `vehicle_rm` (`SCHED_FIFO` 50 on Core 0) and `laya_router` / `sim_telemetry` (`SCHED_FIFO` 40/38 on Core 1) continue uninterrupted. | Zero missed 100 Hz ticks in `vehicle_rm` during AI core saturation (Grade C). |

---

## 3. Non-Functional Gates

* **NFR-01 (100 Hz Rule Cadence):** `vehicle_rm` evaluates compiled rules at 100 Hz (10 ms period) with `0.0 ms` AI inference in the hot loop.
* **NFR-02 (Laya Routing Latency):** Deployed Laya (`ladecided`) single-pass decision targets `~33 ms` (`< 50 ms`, Grade C).
* **NFR-03 (Zero-Malloc Hot Loop):** ASan + static inspection confirms zero `malloc`/`free` inside `apex_eval_100hz_tick()`.
* **NFR-04 (Offline Operation):** Full 3-act flow runs in network-isolated QEMU with zero cloud APIs.
