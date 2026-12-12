# Demo Video Script — QNX Apex-SDV (`qnx-apex-sdv`)

> **Total Target Runtime:** `2:55` (strictly under 3:00 Devpost cap)  
> **Structure:** `0:00–0:50` Pre-rendered Animated Intro (`submissions/apex-sdv-intro/out.mp4` + VO) + `0:50–2:45` **80% Live Demo + 20% Glassmorphic Side Card + VO** + `2:45–2:55` Closing Card (`scripts/intro_outro_slides.html?slide=2`)  
> **Canvas & Format:** `1920×1080`, `60 fps` MP4 (`submissions/video/QNX-Apex-SDV-Final-Demo.mp4`)  
> **Timing Caveat:** Every latency figure shown or spoken is badged **Grade C — QEMU Emulated** (relative only).

---

## 1. Recording Setup (3-Pane Live Stage)

Record the raw live screen capture (`<Raw>.mp4`) at `1920×1080` (`60 fps`, clean mic/silent raw capture — voiceover is synthesized and synced in post) using this **3-pane layout** (no `Alt-Tab` overlays, no `ls` exploration clutter):

| Screen Region | Contents | Purpose in 80/20 Compositor |
|---|---|---|
| **Top-Left Pane** | **QNX 8.0 QEMU SSH Terminal** (`root@127.0.0.1:2222`) | Shows `uname -a`, `ls -l /dev/vehicle/`, `pidin` (`vehicle_rm` at `50f` on Core 0, `laya_router` at `40f` on Core 1, `vlm_worker`/`apex_agents` at `10r`/`12r` on AI cores `0x3C`), and `verify_qnx_qemu.sh` / live subsystem checks |
| **Bottom-Left Pane** | **Live QNX Fault & Bridge Terminal** (`slog2info -w` + `apex_mock_bridge.py`) | Shows `slog2info -w` printing the `coolant_pump_drv` fault and `WrenchOS` healing/respawn events alongside `ws://127.0.0.1:9092/apex` bridge status |
| **Right Half** | **QNX Apex-SDV Cockpit UI** (`http://127.0.0.1:5173`) | HUD-themed 3-column cockpit (`Laya System 1 Router`, `QNX ReAct Sub-Agents`, `TorqueForge → 100 Hz Engine`) matching the intro video visual identity |

> **20% Glassmorphic Side Card + Header/Footer:** During assembly, the `1920×1080` recording fits cleanly into the `1536×864` main stage with a `384×1080` HUD-themed glassmorphic side card highlighting **"Why It Matters"** developer pain-points solved per act.

---

## 2. Intro Video + Voiceover (`0:00–0:50`)

**Source Video:** [`submissions/apex-sdv-intro/out.mp4`](submissions/apex-sdv-intro/out.mp4) (already rendered, 6 animated HUD slides).

| Slide & Window | On-Screen Visual | Exact Intro Voiceover |
|---|---|---|
| **Slide 1 · 0:00–0:10** | **The Problem** — Live wheel-slip gauge rising to 72%, generic Traction Control warning, *"AI on every tick = latency spikes / Static rules = can't adapt"* | *"The car slides on wet gravel, and all the driver gets is a warning light. Heavy AI on every tick slows reflexes. Static rules can't adapt."* |
| **Slide 2 · 0:10–0:21** | **Meet QNX Apex-SDV** — Reticle emblem + 4-Tier Stack (`T1 Laya ~33 ms*`, `T2A qnx-vlm-pipeline`, `T2B qnx-agent-runtime`, `T0 vehicle_rm 100 Hz / 0.0 ms AI*`) | *"Meet QNX Apex-SDV. A fast reflex layer decides when to think. Local vision reads the road. Specialist agents reason. And a real-time QNX 8.0 core does the driving."* |
| **Slide 3 · 0:21–0:31** | **The Solution, Live** — `PITWALL` (`WET_GRAVEL`), `WRENCHOS` (`respawn_qnx_subsystem`), `TORQUEFORGE` (`INV-LIGHT-01` → `ACCEPTED 100 Hz`) | `0:21` *"One agent adapts grip to any surface."* `0:23.5` *"One heals faults, not just flashes a light."* `0:26` *"And one lets drivers program the car in plain language, and rejects anything unsafe."* |
| **Slide 4 · 0:31–0:36** | **Zero AI in the Loop** — `0.0 ms` control-loop AI latency, 100% offline, invariant-checked, 10 ms heartbeat waveform | *"Zero AI in the hundred-hertz loop. Fully offline. Safe before it goes live."* |
| **Slide 5 · 0:36–0:45** | **Built on Native QNX** — `/dev/vehicle/*`, `SCHED_FIFO 50` + `RUNMASK`, `_NTO_CHF_DISCONNECT`, `timer_create` 100 Hz, `slog2`, `procmgr_ability` + `mlockall` | *"Native QNX 8.0 underneath: dedicated vehicle interfaces, guaranteed CPU priority, a fixed hundred-hertz heartbeat, readable fault logs, and least-privilege AI."* |
| **Slide 6 · 0:45–0:50** | **Close** — `QNX Apex-SDV`, `Apache-2.0`, `github.com/KhyatiNinad/qnx-apex-sdv`, *"Now, let's watch it live: a full EV drive →"* | *"QNX Apex-SDV. Open source. Now, let's watch a full EV drive."* |

---

## 3. Live Demo Scene-by-Scene Plan (`0:50–2:55`)

| Window | Act / Scene | Live Screen Action (What to Click & Show) | 20% Side Card ("Why It Matters") | Exact Voiceover Narration |
|---|---|---|---|---|
| **0:50–1:25** | **Act 1: PitWall Adaptive Dynamics** | **`0:50`** Hold on dry tarmac (`route: "auto"`, `~32 ms` Grade C, `0` ReAct steps) while Top-Left shows `uname -a`, `ls -l /dev/vehicle/`, and `pidin`.<br>**`0:58`** Click **`1. Wet Gravel → PitWall`**. `SLIP` jumps to `0.29`, `grip_margin_ratio` unc hits `0.31`, and Laya switches to `REVIEW`.<br>**`1:05–1:25`** Blinking markers step through `PitWall [1/3]` (`SmolVLM` road-cam) → `[2/3]` (`solve_chassis_dynamics`) → `[3/3]` (`AWD 50/50`, `REGEN 35%`). | **System 1 Escalation**<br>• Cruise stays `auto` (~32 ms, Grade C, 0 ReAct steps)<br>• Slip (`0.29`) + unc (`0.31`) wakes `PitWall`<br>• Offline `SmolVLM` + grip solver via `/dev/vehicle/chassis` | **`0:50`** *"While cruising on dry tarmac, our System 1 Laya model routes to auto in around thirty-two milliseconds with zero agent overhead."* **`0:58`** *"As the car hits wet gravel, wheel slip jumps to zero-point-two-nine, pushing grip uncertainty to zero-point-three-one. Because wheel sensors alone can't tell gravel from ice, Laya escalates to PitWall—which classifies the road camera via local SmolVLM, runs our deterministic grip solver, and shifts AWD torque to fifty-fifty via `/dev/vehicle/chassis`."* |
| **1:25–2:00** | **Act 2: WrenchOS Self-Healing Recovery** | **`1:25`** Click **`2. Pump Fault → WrenchOS Heal`**. `coolant_pump_drv` chip drops `OFF`, `PUMP` turns red `FAULT`, `INV` climbs to `88.4°C`, and Laya flags `fault_severity: 4 / 5`.<br>**`1:35–2:00`** Bridge terminal logs `slay` → respawn + `test_e2e_3acts`; blinking markers step through `WrenchOS [1/3]` (`query_slog2_logs`) → `[2/3]` (`respawn_qnx_subsystem`) → `[3/3]` (`PUMP: ONLINE`, `HVAC: 1.2 kW`, `SPEED: 50 km/h`). | **Self-Healing vs. Warning Lights**<br>• Separates tripped QNX driver from hardware failure<br>• Reads `/dev/vehicle/thermal` + `slog2`<br>• Respawns `coolant_pump_drv` & bounds limp range | **`1:25`** *"Next, we fault the isolated user-space coolant pump driver—the service LED drops offline and inverter temperature climbs to eighty-eight degrees."* **`1:36`** *"Laya scores fault severity four out of five and wakes WrenchOS. Instead of a generic warning light, WrenchOS inspects `/dev/vehicle/thermal` and `slog2`, proves the inverter is healthy, respawns `coolant_pump_drv` on QNX, and caps HVAC to one-point-two kilowatts so the car keeps moving safely."* |
| **2:00–2:30** | **Act 3: TorqueForge Self-Correcting NL Compiler** | **`2:00`** Focus on Column 3 prompt: `"If gravel or inverter >= 85C, cut headlights and cap speed at 45 km/h"`.<br>**`2:04`** Click **`3. Compile & Deploy to 100 Hz Engine`** → blinking red **Step 1: `REJECTED [INV-LIGHT-01]`** card.<br>**`2:15–2:30`** Blinking **Step 2: Self-Correction** (keeps `LIGHTS: ON`, sheds HVAC) → green **Step 3: Hot-Deployed to `/dev/vehicle/rules`**. | **Safe Plain-Language Rules**<br>• Driver asks to cut headlights<br>• Compiled C verifier blocks `INV-LIGHT-01`<br>• Self-corrects & hot-deploys to `/dev/vehicle/rules` | **`2:00`** *"Now watch TorqueForge compile plain language into a deterministic hundred-hertz rule."* **`2:04`** *"The driver asks to cut headlights on gravel or thermal stress to save power—our compiled C verifier inside `/dev/vehicle/rules` rejects that immediately under invariant `INV-LIGHT-01`."* **`2:16`** *"TorqueForge reads the violation, self-corrects the JSON rule to shed cabin HVAC while keeping headlights on, and hot-deploys it to the hundred-hertz engine."* |
| **2:30–2:55** | **100 Hz Runtime Proof & Outro** | **`2:30`** Click **`4. Trigger ≥85°C`** → `INV` hits `86.4°C`, compiled rule blinks green **`FIRING @ 100Hz (0ms AI)`**, `SPEED` caps at `45 km/h`, `LIGHTS: ON`.<br>**`2:45–2:55`** Cut to Closing Card (`scripts/intro_outro_slides.html?slide=2`) with `github.com/KhyatiNinad/qnx-apex-sdv`, Apache-2.0, and Grade C disclaimer. | **0.0 ms AI Control Loop**<br>• `FIRING @ 100Hz (0ms AI)`<br>• `SCHED_FIFO 50` + Core 0 isolation<br>• Apache-2.0 · Grade C QEMU prototype | **`2:30`** *"When inverter temperature crosses eighty-five degrees, the compiled rule fires at a deterministic hundred hertz—capping speed at forty-five with headlights on and zero runtime AI latency, backed by QNX 8.0 `SCHED_FIFO` isolation."* **`2:45`** *"QNX Apex-SDV: self-healing, self-tuning, and safely programmable on QNX OS 8.0."* |

---

## 4. Ready Reference — Copy-Paste Recording Sheet

Run these in order before hitting **Record** in OBS (`1920×1080`, `60 fps`), keeping the 3 panes cleanly arranged:

### Pre-Flight A: Start Host Bridge & Cockpit UI (PowerShell + WSL2)

```powershell
# Terminal 1 (Windows PowerShell — requires Node.js 18+; WSL2 has Node v12 while Windows has v20.17.0):
cd c:\SKAN\qnx-harness-adapter\hackathon-entry\entry-07-qnx-apex-sdv\ui
npm install
npm run dev -- --host 127.0.0.1 --port 5173
```

```bash
# Terminal 2 (Bottom-Left Pane — Host/WSL2): Start WebSocket bridge (:9092) + watch logs
# Use live QNX QEMU polling (SSH port 2222), or add --offline-mock if recording UI preview only
cd /mnt/c/SKAN/qnx-harness-adapter/hackathon-entry/entry-07-qnx-apex-sdv
python3 scripts/apex_mock_bridge.py --port 9092
```

### Pre-Flight B: Ensure SmolVLM on QEMU, Cross-Compile & Verify QNX OS 8.0 (WSL2)

```bash
# 1. Preflight: ensure SmolVLM-256M-Instruct + mmproj weights are on QNX QEMU and test llama-server
cd /mnt/c/SKAN/qnx-harness-adapter/hackathon-entry/entry-07-qnx-apex-sdv
bash scripts/fetch_smolvlm_qemu.sh

# 2. Cross-compile for QNX OS 8.0 x86_64 and run full QNX verification suite
source ~/qnx800/qnxsdp-env.sh
cmake --preset qnx-x86_64
cmake --build build-qnx -j
bash scripts/verify_qnx_qemu.sh
```

### Top-Left Pane: QNX OS 8.0 QEMU SSH Proof (`ssh -i ~/.ssh/qnx-target -p 2222 qnxuser@127.0.0.1`)

```sh
# 1. Start ALL 4 tiers via init_apex_rt.sh (copied to /tmp/apex_verify/ by Pre-Flight B)
#    VLM_MODEL=smol is default; set VLM_MODEL=qwen3.5-2b to switch
APEX_BIN_DIR=/tmp/apex_verify APEX_CFG_DIR=/tmp/apex_verify VLM_MODEL=smol sh /tmp/apex_verify/init_apex_rt.sh

# 2. Prove QNX OS 8.0, native /dev/vehicle/* nodes, and SCHED_FIFO / RUNMASK thread priority
uname -a
ls -l /dev/vehicle/
pidin -F "%a %b %N %p %r" | grep -E "vehicle_rm|coolant_pump|ladecided|laya|sim_telemetry|llama-server|vlm|apex_agents"

# 3. Verify VLM (llama-server :8080) and Laya (ladecided :8081) are up on QNX
curl -s http://127.0.0.1:8080/health && echo ""
curl -s http://127.0.0.1:8081/v1/models && echo ""

# 4. Inspect live /dev/vehicle/state and /dev/vehicle/rules
cat /dev/vehicle/state
cat /dev/vehicle/rules
```

### Bottom-Left Pane: Live `slog2` Fault & `WrenchOS` Respawn Tail (QNX SSH)

```sh
# Stream live slog2 fault & WrenchOS healing entries on QNX OS 8.0
slog2info -w | grep -iE "apex|vehicle|coolant|wrench"
```

```sh
# Optional: Run the native QNX 3-act E2E verification binary directly on QEMU during B-roll
/tmp/apex_verify/test_e2e_3acts /tmp/apex_verify/apex_policy.yaml
```

### Right Half: Cockpit UI (`http://127.0.0.1:5173`) Live Click Sequence

1. **Dry Tarmac Cruise (`0:50–1:00`):** Leave on initial state (`Laya: 32.4 ms (AUTO)`, `0` ReAct steps, `100 Hz Loop` pulsing green). Toggle `QNX QEMU: LIVE` if streaming from live `vehicle_rm`.
2. **Act 1 (`1:00–1:25`):** Click **`1. Wet Gravel → PitWall`** → pause 4–5 seconds so viewer reads `WET_GRAVEL`, `grip_margin_ratio` unc `0.31`, `route: "review"`, and the 3 `PitWall` trace cards (`50/50` AWD, `35%` regen).
3. **Act 2 (`1:25–2:00`):** Click **`2. Pump Fault → WrenchOS Heal`** → watch `Pump: FAULT` (red) + `inverter_c` climb briefly before `WrenchOS` prints `query_slog2_logs` → `respawn_qnx_subsystem` → `apply_limp_profile`, restoring `Pump: ONLINE` and `HVAC: 1.2 kW`.
4. **Act 3 (`2:00–2:30`):** Ensure the prompt reads `If gravel or inverter >= 85C, cut headlights and cap speed at 45 km/h` and click **`3. Compile & Deploy to 100 Hz Engine`** → pause to highlight the red **`REJECTED [INV-LIGHT-01]`** card, then the green **`VERIFIER PASSED`** self-corrected rule.
5. **100 Hz Proof (`2:30–2:45`):** Click **`4. Trigger ≥85°C`** (next to `COMPILED RULES`) so `inverter_c` crosses `85.0°C` (`86.4°C`) and the compiled rule flips/glows green **`FIRING @ 100Hz (0ms AI)`**, capping speed at `45 km/h` with `Lights: ON`.
6. **Closing Card (`2:45–2:55`):** Open `scripts/intro_outro_slides.html?slide=2` in Edge/Chrome (`F11` fullscreen) — or let Phase 3 compositor splice it directly after the live clip.
