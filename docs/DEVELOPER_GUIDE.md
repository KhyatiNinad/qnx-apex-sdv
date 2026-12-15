# Developer Guide — QNX Apex-SDV (`qnx-apex-sdv`)

> **Target:** QNX OS 8.0 (`qcc`/`q++`, C11 + C++17) & Linux/WSL2 Host (`gcc`/`g++`)  
> **Prerequisites:** See [`QNX_SETUP.md`](QNX_SETUP.md) for QNX QEMU, `llama.cpp`, `onnxruntime`, and model setup, and [`../installation-guide.md`](../installation-guide.md) for build steps.

---

## 1. Repository & File Roles

| Path | Role |
|---|---|
| [`CMakeLists.txt`](../CMakeLists.txt) | Root build linking `qnx_vlm_pipeline::vlm_core` and `qnx_agent_runtime::sdk` |
| [`CMakePresets.json`](../CMakePresets.json) | Presets: `host-release`, `host-asan`, `qnx-x86_64`, `qnx-aarch64le` |
| [`cmake/qnx-toolchain.cmake`](../cmake/qnx-toolchain.cmake) | QNX SDP 8.0 `qcc`/`q++` cross-compile toolchain |
| [`common/include/apex_vehicle.h`](../common/include/apex_vehicle.h) | Shared `/dev/vehicle/*` IPC structs and `DCMD_VEH_*` `devctl()` macros |
| [`common/include/apex_rules.h`](../common/include/apex_rules.h) | Compiled 100 Hz rule schema and `INV-*` invariant verifier codes |
| [`common/src/apex_core.c`](../common/src/apex_core.c) | Pure C 100 Hz rule engine, grip/thermal solvers, and invariant verifier |
| [`common/src/jsmn_rule_parser.c`](../common/src/jsmn_rule_parser.c) | Zero-malloc strict JSON rule parser rejecting `NaN`/`Inf` and oversize payloads |
| [`qnx_runtime/vehicle_rm/vehicle_rm.c`](../qnx_runtime/vehicle_rm/vehicle_rm.c) | Tier 0 Resource Manager (`/dev/vehicle/{state,chassis,thermal,rules,events}`), `SCHED_FIFO` `50` on Core `0`, `actuard` bounds, and low-priority pump respawn supervisor |
| [`qnx_runtime/coolant_pump_drv/coolant_pump_drv.c`](../qnx_runtime/coolant_pump_drv/coolant_pump_drv.c) | Isolated QNX user-space coolant pump driver (faulted via `slay` and respawned in Act 2) |
| [`qnx_runtime/sim_telemetry/sim_telemetry.c`](../qnx_runtime/sim_telemetry/sim_telemetry.c) | Tier 1 100 Hz EV dynamics & terrain/fault plant simulator (Core `1`, `SCHED_FIFO` `38`) |
| [`qnx_runtime/laya_router/laya_router.cpp`](../qnx_runtime/laya_router/laya_router.cpp) | Tier 1 System 1 client querying deployed `ladecided` (`:8081/v1/systemone`) or local `libladecide` |
| [`qnx_runtime/vlm_worker/vlm_worker.cpp`](../qnx_runtime/vlm_worker/vlm_worker.cpp) | Tier 2A VLM worker linking `qnx_vlm_pipeline::vlm_core` → `llama-server` (`:8080`) |
| [`qnx_runtime/apex_agents/apex_agents.cpp`](../qnx_runtime/apex_agents/apex_agents.cpp) | Tier 2B ReAct Orchestrator (`PitWall`, `WrenchOS`, `TorqueForge`) on `qnx_agent_runtime::sdk` |
| [`qnx_runtime/configs/init_apex_rt.sh`](../qnx_runtime/configs/init_apex_rt.sh) | QNX OS 8.0 `SCHED_FIFO`/`SCHED_RR` + `on -C` core-pinning bootstrap |
| [`qnx_runtime/configs/apex_policy.yaml`](../qnx_runtime/configs/apex_policy.yaml) | Signed HMAC tool policy for `PitWall`, `WrenchOS`, and `TorqueForge` |
| [`scripts/fetch_smolvlm_qemu.sh`](../scripts/fetch_smolvlm_qemu.sh) | Downloads/copies `SmolVLM-256M-Instruct` + `mmproj` to QNX QEMU and checks `:18080/health` |
| [`scripts/verify_qnx_qemu.sh`](../scripts/verify_qnx_qemu.sh) | Stages QNX binaries to `/tmp/apex_verify/` and runs unit, E2E, `/dev/vehicle/*`, and smoke checks |
| [`scripts/apex_mock_bridge.py`](../scripts/apex_mock_bridge.py) | Bidirectional WebSocket bridge (`ws://127.0.0.1:9092/apex`) between Cockpit UI and QNX QEMU |
| [`ui/src/components/ApexSdvCockpit.tsx`](../ui/src/components/ApexSdvCockpit.tsx) | 3-column HUD Cockpit UI (`http://127.0.0.1:5173`) |
| [`tests/`](../tests) | Unit (`test_apex_core`), integration, and 3-act E2E (`test_e2e_3acts`) suites |

---

## 2. Cockpit UI, WebSocket Bridge & QNX QEMU Wiring

![QNX Apex-SDV Cockpit UI, WebSocket Bridge, and QNX QEMU Wiring](assets/apex-sdv-ui-bridge-flow.svg)

The React Cockpit ([`ApexSdvCockpit.tsx`](../ui/src/components/ApexSdvCockpit.tsx)) opens a WebSocket connection to `ws://127.0.0.1:9092/apex` (served by [`scripts/apex_mock_bridge.py`](../scripts/apex_mock_bridge.py), with automatic 2-second reconnect and a **LOCAL SIM MODE** fallback when offline):

- **Downstream (QNX QEMU → Bridge → UI every 1.5s):**
  - `apex_mock_bridge.py` runs `ssh -i ~/.ssh/qnx-target -p 2222 qnxuser@127.0.0.1` to read `/dev/vehicle/state`, inspect `pidin -F '%a %b %N'` for `vehicle_rm`, `coolant_pump_drv`, `sim_telemetry`, `ladecided`, `laya_router`, `llama-server`, `vlm_worker`, and `apex_agents`, and check `/tmp/apex_agents_armed.flag`.
  - It emits `{ "qnx_live", "services": {...}, "vehicle": {...} }` JSON frames to update the Cockpit HUD and service chips.
- **Upstream (UI → Bridge → QNX QEMU):**
  - `SCENARIO_WET_GRAVEL`: Invokes `laya_router --laya-url http://127.0.0.1:8081/v1/systemone --surface WET_GRAVEL --slip 0.29` and `vlm_worker --server 127.0.0.1:8080 --allow-stub --scene WET_GRAVEL --image-rgb /tmp/apex_verify/road_wet_gravel.rgb`.
  - `SCENARIO_PUMP_FAULT`: Runs `sudo -n slay -f -Q coolant_pump_drv`, respawns `coolant_pump_drv`, reads `/dev/vehicle/thermal`, and runs `test_e2e_3acts`.
  - `COMPILE_NL_RULE`: Invokes `laya_router --prompt ...`, then `apex_agents --demo --policy /tmp/apex_verify/apex_policy.yaml` and `test_e2e_3acts` (demonstrating `INV-LIGHT-01` rejection, self-correction, and hot-deploy).
  - `TRIGGER_THERMAL_85`: Reads `/dev/vehicle/rules` to confirm the 100 Hz compiled rule fires (`51.51 µs` p99 execution, `851.79 µs` p99 loop cadence deviation, Grade C) without runtime AI in the hot loop.

---

## 3. Demo & Verification Commands

### Step 1: Preflight SmolVLM-256M & Stage QNX Binaries

```bash
# 1. Verify SmolVLM-256M + mmproj on QNX QEMU (creates /data/home/qnxuser/models)
bash scripts/fetch_smolvlm_qemu.sh

# 2. Cross-compile for QNX x86_64 and stage + verify /tmp/apex_verify on QEMU
source ~/qnx800/qnxsdp-env.sh
cmake --preset qnx-x86_64
cmake --build build-qnx -j
bash scripts/verify_qnx_qemu.sh
```

### Step 2: Boot All 4 Tiers Inside QNX QEMU (`ssh -p 2222 qnxuser@127.0.0.1`)

```sh
# Launch Tier 0 (vehicle_rm, coolant_pump_drv), Tier 1 (ladecided, laya_router, sim_telemetry),
# Tier 2A (llama-server, vlm_worker), and Tier 2B (apex_agents)
APEX_BIN_DIR=/tmp/apex_verify APEX_CFG_DIR=/tmp/apex_verify VLM_MODEL=smol \
  sh /tmp/apex_verify/init_apex_rt.sh

# Health checks for Tier 2A llama-server (:8080) and Tier 1 ladecided (:8081)
curl -s http://127.0.0.1:8080/health && echo ""
curl -s http://127.0.0.1:8081/v1/models && echo ""

# Stream live QNX system logger events (faults, WrenchOS respawn, TorqueForge deploys)
slog2info -w | grep -iE "apex|vehicle|coolant|wrench"
```

### Step 3: Launch Host WebSocket Bridge & Cockpit UI

```bash
# Terminal 1 (Host): Live QNX QEMU bridge (add --offline-mock for host-only preview)
python3 scripts/apex_mock_bridge.py --port 9092

# Terminal 2 (Host): React + Vite Cockpit UI (http://127.0.0.1:5173)
cd ui && npm install && npm run dev
```

---

> **Trademark Notice:** `"QNX"` is a descriptive term only. This project is not affiliated with, sponsored by, or endorsed by BlackBerry Limited or QNX Software Systems.
