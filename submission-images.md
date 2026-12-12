# Submission Images — QNX Apex-SDV (`qnx-apex-sdv`)

> 6 submission images · Image 1 is the thumbnail (3:2 ratio, `1200×800 px` recommended)  
> Rendered into `submissions/images/` during final asset assembly.  
> All latency figures are badged **Grade C — QEMU Emulated** (relative only).

---

## Image 1 — Thumbnail (3:2)

**Filename:** `thumbnail-qnx-apex-sdv.png`  
**Dimensions:** `1200×800 px` (3:2)

**What it shows:**  
Hero composite of **QNX Apex-SDV**: the HUD-themed 3-column Cognitive-Deterministic EV Cockpit showing `Laya (~32 ms, Grade C)`, `PitWall` / `WrenchOS` / `TorqueForge` ReAct tool traces over `/dev/vehicle/*`, and a live `FIRING @ 100Hz (0ms AI)` compiled rule, paired with the QNX OS 8.0 Automotive & Mobility badge.

**Caption:** QNX Apex-SDV — Self-healing, self-tuning, natural-language-programmable SDV OS on QNX OS 8.0.

---

## Image 2 — QNX OS 8.0 Proof (`uname -a`, `/dev/vehicle/*`, `pidin`)

**Filename:** `qnx-proof-vehicle-rm.png`  
**Dimensions:** `1920×1080 px` (extracted from `0:50–1:05` Opening Live Frame)

**What it shows:**  
Live QNX OS 8.0 QEMU terminal displaying `uname -a`, `ls -l /dev/vehicle/` (`state`, `chassis`, `thermal`, `rules`, `events`), and `pidin -F "%a %b %N %p %r"` proving `vehicle_rm` (`50f` `SCHED_FIFO` on RT Core 0) isolated from `vlm_worker` / `apex_agents` (`10r`/`12r` `SCHED_RR` on AI cores), paired with dry-tarmac `route: "auto"` on the Cockpit.

**Caption:** Native QNX OS 8.0 `/dev/vehicle/*` Resource Managers with `SCHED_FIFO` priority preemption and `ThreadCtl(_NTO_TCTL_RUNMASK)` CPU isolation.

---

## Image 3 — 4-Tier Composable Ecosystem Architecture Diagram

**Filename:** `apex-sdv-architecture.png`  
**Dimensions:** `1200×660 px` (rendered from `docs/assets/apex-sdv-architecture.svg`)

**What it shows:**  
Light frosted-glass architecture diagram using the QNX Apex-SDV palette illustrating how `qnx-apex-sdv` composes **Deployed Laya** (`qnx-decision-inference` `ladecided` `/v1/systemone` ~33 ms), **`qnx-vlm-pipeline`** (`qnx_vlm_pipeline::vlm_core` + `llama-server --mmproj`), **`qnx-agent-runtime` SDK** (`agentd` / `agent-gwd` / `actuard`), and **Tier 0 `/dev/vehicle/*`** 100 Hz C engine. *(Also paired with `docs/assets/apex-sdv-deployment-topology.svg` in the repository README.)*

**Caption:** 4-Tier neuro-symbolic separation on QNX OS 8.0 reusing `qnx-vlm-pipeline`, `qnx-agent-runtime`, and deployed Laya.

---

## Image 4 — Act 1: PitWall Adaptive Dynamics (`VLM + Laya + /dev/vehicle/chassis`)

**Filename:** `act1-pitwall-wet-gravel.png`  
**Dimensions:** `1920×1080 px` (extracted from Act 1, `0:50–1:25`)

**What it shows:**  
Cockpit during the Wet Gravel Hairpin transition: `WET_GRAVEL`, slip `0.29`, Laya escalates `route: "review"` (`grip_margin_ratio` uncertainty `0.31`), and `PitWall` executes `query_vlm_surface` (`WET_GRAVEL`), `solve_chassis_dynamics`, and `apply_chassis_tuning` to shift AWD torque split to `50/50` and cap regen at `35%`.

**Caption:** Act 1 — Laya System 1 escalates wet gravel slip to `PitWall`, fusing local VLM surface context with deterministic AWD/regen tuning.

---

## Image 5 — Act 2: WrenchOS Fault Diagnosis & QNX Driver Respawn

**Filename:** `act2-wrenchos-self-healing.png`  
**Dimensions:** `1920×1080 px` (extracted from Act 2, `1:25–2:00`)

**What it shows:**  
Cockpit + docked `slog2info -w` terminal during the Coolant Pump Driver Fault: Laya flags `fault_severity.score: 4`, `WrenchOS` runs `query_slog2_logs` → `respawn_qnx_subsystem("coolant_pump")` → `apply_limp_profile`, restoring `Pump: ONLINE` and capping HVAC to `1.2 kW`.

**Caption:** Act 2 — `WrenchOS` diagnoses a tripped QNX user-space coolant pump driver via `slog2`, respawns it live, and applies bounded limp-home limits.

---

## Image 6 — Act 3: TorqueForge `INV-LIGHT-01` Rejection, Self-Correction & 100 Hz Execution

**Filename:** `act3-torqueforge-100hz-rule.png`  
**Dimensions:** `1920×1080 px` (extracted from Act 3, `2:00–2:45`)

**What it shows:**  
Cockpit showing the full `TorqueForge` self-correction trace: red Step 1 `REJECTED [INV-LIGHT-01]` when the driver asked to cut headlights, Step 2 invariant inspection, green Step 3 `VERIFIER PASSED` (shedding HVAC to `1.2 kW` while keeping `Headlights: ON`), and the compiled rule glowing green `FIRING @ 100Hz (0ms AI)`.

**Caption:** Act 3 — Deterministic verifier blocks an unsafe NL rule (`INV-LIGHT-01`), `TorqueForge` self-corrects, and `/dev/vehicle/rules` executes at 100 Hz with 0.0 ms AI latency.
