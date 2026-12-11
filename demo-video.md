# Demo Video Script — QNX Apex-SDV (`qnx-apex-sdv`)

> **Target Runtime:** `2:55` (strictly under 3:00 Devpost cap, ~445 spoken words at ~148 WPM).  
> **Format:** **80% Live Demo + 20% Glassmorphic Side Card + Voiceover** (`1920×1080`, `60 fps`).  
> Follows the 3-Act Continuous Drive outlined in [`../IMPLEMENTATION-PLAN-AGENT-RUNTIME-QNX-APEX-SDV.md`](../IMPLEMENTATION-PLAN-AGENT-RUNTIME-QNX-APEX-SDV.md).  
> All latency shown is **Grade C — QEMU Emulated** (state aloud at first latency figure).

---

## Recording Setup

| Item | Value |
|---|---|
| **Recorder** | OBS Studio at `1920×1080`, `60 fps` |
| **Pane Layout** | **Main Stage (80%):** `ApexSdvCockpit` (`http://127.0.0.1:5173`) paired with a docked **QNX 8.0 QEMU terminal** (`qnxuser@127.0.0.1:2222` showing `ls -l /dev/vehicle`, `slog2info -w`, and `pidin` priority/affinity) · **Side Card (20%):** Glassmorphic narrative card + enhanced `scripts/intro_outro_slides.html` for Hero Intro & Outro |
| **Audio** | Clean microphone narration (no background music). Captions ON. |
| **Timing Caveat** | Every latency figure on screen is badged **Grade C — QEMU Emulated** |

---

## Scene-by-Scene Plan (`2:55` Total)

| Window | Act / Scene | Screen & Visual Action | Exact Voiceover Narration | On-Screen Highlight |
|---|---|---|---|---|
| **0:00–0:20** | **Intro + Highway Cruising (`route: auto`)** | Animated Intro Slide (`scripts/intro_outro_slides.html`) → **QNX Apex-SDV Cockpit** cruising on dry tarmac. Laya badge pulses green (`~32 ms`, `route: auto`, `score: 0`). Docked QNX terminal shows `ls -l /dev/vehicle/*` and `pidin` (`vehicle_rm` at `50f`). | *"Modern software-defined vehicles face a tension between fast reflexes and deep reasoning. Run heavy AI on every tick, and latency spikes; stay purely static, and the car can't adapt to messy roads, cascading faults, or plain-language rules. Meet QNX Apex-SDV on QNX OS 8.0."* | `Laya: 32.4 ms · route="auto" · 0 ReAct steps (Grade C)` |
| **0:20–0:55** | **Act 1 — PitWall Dynamics (`0:20–0:55`)** | Road shifts to **Wet Gravel Hairpin**. Laya switches to `route: "review"` (`grip_margin_ratio` uncertainty `0.31`). **PitWall Sub-Agent** runs `query_vlm_surface` (`qnx-vlm-pipeline` + `llama-server`) → `solve_chassis_dynamics` → `apply_chassis_tuning`. | *"As the vehicle enters a wet gravel hairpin, slip rises and Laya routes to review. Our QNX Agent Runtime orchestrator dispatches the PitWall sub-agent—which queries our local VLM library for road surface context, runs a deterministic grip and weight-transfer solver, and shifts torque split to fifty-fifty while capping regen braking via `/dev/vehicle/chassis`."* | `PitWall` → `torque_split_front: 0.50` · `regen_pct: 0.35` |
| **0:55–1:40** | **Act 2 — WrenchOS Self-Healing (`0:55–1:40`)** | Inject **Coolant Pump Driver Fault** (`pump_alive: false`, `inverter_c` climbing to `91°C`). Laya escalates (`fault_severity.score: 4`). **WrenchOS Sub-Agent** inspects `/dev/vehicle/thermal` and `slog2`, runs `solve_thermal_envelope`, calls `respawn_qnx_subsystem("coolant_pump")`, and applies a limp-home profile. | *"Next, we inject a tripped coolant pump driver while inverter temperature climbs. Laya flags a high-severity fault and wakes WrenchOS. Instead of a blind warning light, WrenchOS checks `/dev/vehicle/thermal` and `slog2`, computes safe thermal headroom deterministically, respawns the faulted QNX subsystem, and applies a bounded limp-home profile so the vehicle keeps moving safely."* | `WrenchOS` → `respawn_qnx_subsystem` · `limp_active: true` |
| **1:40–2:30** | **Act 3 — TorqueForge Self-Correcting Compiler (`1:40–2:30`)** | Type NL rule: *"If gravel or inverter >= 85°C, cut headlights and cap speed at 45 km/h."* Watch **Step 1: REJECTED (`INV-LIGHT-01`)**, **Step 2: Self-Correction** (keeps headlights on, sheds HVAC), **Step 3: Deployed to 100 Hz C Engine**. | *"Now watch TorqueForge compile natural language into a deterministic 100-hertz rule—with zero AI in the runtime loop. The driver asks to cut headlights on gravel or thermal stress. Our deterministic rule verifier rejects that immediately under `INV-LIGHT-01`. TorqueForge reads the violation, self-corrects the JSON rule to shed cabin HVAC while keeping headlights on, and hot-deploys it to `/dev/vehicle/rules`."* | `REJECTED: INV-LIGHT-01` → `ACCEPTED` · `100 Hz (0 ms AI)` |
| **2:30–2:55** | **100 Hz Execution Proof + Outro** | Toggle `inverter_c` past `85°C`—compiled rule fires on the next 10 ms tick with `0.0 ms` AI inference overhead while high-priority QNX threads stay locked. Close on Outro Slide (`scripts/intro_outro_slides.html`). | *"When inverter temperature crosses eighty-five degrees, the compiled rule fires at a deterministic hundred hertz with zero runtime AI delay—backed by QNX 8.0 real-time scheduling, `/dev/vehicle/*` resource managers, and strict invariant verification. Simulation prototype on QNX 8.0 QEMU."* | `100 Hz Rule Active · Runtime AI Latency: 0.0 ms` |

---

## Intro / Outro Animated HTML Slides (`scripts/intro_outro_slides.html`)

Enhance the glassmorphic `1920×1080` animated HTML deck pattern (from `entry-04-vlm-pipeline/submissions/video/intro.html`) into `scripts/intro_outro_slides.html` with:
- **Opening Card (`0:00–0:08`):** QNX Apex-SDV emblem, 4-Tier Neuro-Symbolic SDV stack summary (`Laya ~33 ms` → `qnx-vlm-pipeline` + `qnx-agent-runtime` → `100 Hz /dev/vehicle/*`), and Automotive & Mobility badge.
- **Closing Card (`2:45–2:55`):** Ecosystem reuse callout (`qnx-vlm-pipeline` library + `qnx-agent-runtime` SDK + deployed `Laya` + `qnx-agentic-kit`), Apache-2.0 repo link (`github.com/KhyatiNinad/qnx-apex-sdv`), and Grade C QEMU timing caveat.

---

## Copy-Paste QNX Proof Commands (Docked Terminal)

```sh
# Prove QNX OS 8.0, native /dev/vehicle/* Resource Managers, and SCHED_FIFO + RUNMASK isolation
uname -a
ls -l /dev/vehicle/
pidin -F "%a %b %N %p %r" | grep -E "vehicle_rm|laya|sim_telemetry|vlm|apex_agents|llama|ladecided"

# Live QNX slog2 fault & WrenchOS healing tail
slog2info -w | grep -iE "apex|vehicle|coolant|wrench"
```
