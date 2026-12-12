# QNX Apex-SDV (`qnx-apex-sdv`)

[![License: Apache-2.0](https://img.shields.io/badge/License-Apache--2.0-blue.svg)](LICENSE)
[![Target: QNX OS 8.0](https://img.shields.io/badge/Target-QNX%20OS%208.0-green.svg)](#quick-start)

**Self-healing, self-tuning, natural-language-programmable Software-Defined Vehicle (SDV) OS on QNX OS 8.0 — composing deployed Laya System 1 routing, `qnx-agent-runtime` SDK, `qnx-vlm-pipeline` library, and a deterministic 100 Hz `/dev/vehicle/*` C Resource Manager.**

> **Timing Caveat:** All timing figures reported here are **Grade C — QEMU Emulated** (software-emulation results only). No hardware WCET benchmarks are claimed; results on real QNX hardware will differ.

---

## What Is `QNX Apex-SDV`?

Modern Software-Defined Vehicles face a structural tension between intelligence and real-time determinism:
1. **Heavy AI in the Control Loop:** Running multimodal VLMs or ReAct agents on every control tick causes latency spikes and fails in network-isolated environments.
2. **Opaque Faults & Unsafe Custom Rules:** Driver crashes go unhealed behind generic warning lights, and naive LLM-to-code rule generation risks violating hard vehicle invariants (such as cutting headlights while moving).

**QNX Apex-SDV resolves this via strict 4-Tier Neuro-Symbolic Separation on QNX OS 8.0:**

- **Tier 0 — Deterministic Physics & 100 Hz Rule Engine (`/dev/vehicle/*`):** Native QNX Resource Manager (`vehicle_rm`, `SCHED_FIFO` prio 50, dedicated RT core via `ThreadCtl(_NTO_TCTL_RUNMASK)`, `mlockall`) running compiled JSON state-machine rules at **100 Hz with 0.0 ms runtime AI latency**, executing grip/thermal physics solvers, enforcing hard invariants (`INV-LIGHT-01`, `INV-MIRROR-01`, `INV-VEL-01`, `INV-TORQUE-01`), and latching safety limits via `qnx-agent-runtime` (`actuard`).
- **Tier 1 — Deployed Laya System 1 Reflex Router (`laya_router` + `sim_telemetry`):** Evaluates live vehicle telemetry and optional driver text in a single pass (~33 ms target, Grade C) via our deployed **Laya 421M** service (`qnx-decision-inference` `ladecided` `/v1/systemone` / `libladecide`) using typed primitives (`choice`, `score`, `noul`). Routine cruising stays `route: "auto"` (0 ReAct steps); novel terrain, faults, or NL rule requests escalate to `route: "review"`.
- **Tier 2A — Local Quantized VLM (`vlm_worker`):** Reuses [`qnx-vlm-pipeline`](https://github.com/KhyatiNinad/qnx-vlm-pipeline) (`qnx_vlm_pipeline::vlm_core` — `FrameQueue`, `VlmPipeline`, `vlm_ipc.h`) talking to QNX's official `llama.cpp` (`0.0.9006-r1`) APK (`llama-server --mmproj`) to classify road surfaces (`DRY_TARMAC`, `WET_GRAVEL`, `MUD`, `ICE`) and underhood scenes offline.
- **Tier 2B — Native QNX ReAct Orchestrator + 3 Sub-Agents (`apex_agents`):** Built on [`qnx-agent-runtime`](https://github.com/KhyatiNinad/qnx-agent-runtime) (`qnx_agent_runtime::sdk` — policy-gated tool mediation, `ApprovalVerifier`, `AuditLogger`, bounded context), dispatching:
  1. **`PitWall`:** Fuses VLM surface + slip/yaw telemetry to tune AWD torque split and regen braking via `/dev/vehicle/chassis`.
  2. **`WrenchOS`:** Diagnoses cascading faults via `/dev/vehicle/thermal` and `slog2`, computes safe thermal/range envelopes, respawns crashed QNX user-space drivers, and applies bounded limp-home profiles.
  3. **`TorqueForge`:** Compiles natural-language driver rules into typed JSON state machines, catches invariant violations (`INV-LIGHT-01`), self-corrects, and hot-deploys to the 100 Hz C engine via `/dev/vehicle/rules`.

---

## Architecture & Deployment Topology

![QNX Apex-SDV 4-Tier Cognitive-Deterministic Architecture](docs/assets/apex-sdv-architecture.svg)

![QNX Apex-SDV Deployment Topology](docs/assets/apex-sdv-deployment-topology.svg)

---

## Composable Ecosystem Architecture

Rather than re-implementing VLM transport, decision inference, or agent safety mediation, `qnx-apex-sdv` composes our three existing QNX OS 8.0 projects:

| Component / Submodule | Repository | Role in `QNX Apex-SDV` |
|---|---|---|
| `deps/qnx-vlm-pipeline` | [`qnx-vlm-pipeline`](https://github.com/KhyatiNinad/qnx-vlm-pipeline) | Linked as library (`qnx_vlm_pipeline::vlm_core`): `FrameQueue`, `VlmPipeline`, `vlm_ipc.h` → `llama-server --mmproj` |
| `deps/qnx-agent-runtime` | [`qnx-agent-runtime`](https://github.com/KhyatiNinad/qnx-agent-runtime) | Linked as SDK (`qnx_agent_runtime::sdk`): policy-gated ReAct loop, `ApprovalVerifier`, `AuditLogger`, `actuard` bounds/watchdog |
| Deployed Laya (`qnx-decision-inference`) | [`qnx-decision-inference`](https://github.com/KhyatiNinad/qnx-decision-inference) | Deployed `ladecided` (`/v1/systemone`) or `libladecide` running Laya 421M FP16 for ~33 ms System 1 `auto` vs. `review` routing |

---

## Quick Start

- **QNX Version:** QNX OS 8.0 / QNX SDP 8.0.0 (`qnx800`)
- **Target:** QEMU `x86_64` with KVM (`QSTI` image, 6 vCPUs, 8 GB RAM, SSH `127.0.0.1:2222`, Cockpit WebSocket `9092` forwarded)
- **Toolchain:** QNX SDP 8.0 `qcc` / `q++` (`gcc_ntox86_64` / `gcc_ntoaarch64le`), CMake 3.20+, Node.js 18+ (for `ui/`)

See **[`docs/QNX_SETUP.md`](docs/QNX_SETUP.md)** for QNX SDP 8.0, QEMU/KVM, `qnxuser` SSH key, `sudo -n`, and `SmolVLM-256M` / `Qwen3.5-2B` / `ladecided` setup, **[`installation-guide.md`](installation-guide.md)** for build and launch steps, and **[`docs/DEVELOPER_GUIDE.md`](docs/DEVELOPER_GUIDE.md)** for Cockpit UI, WebSocket bridge, and demo commands.

---

## Documentation Index

| Document | Purpose |
|---|---|
| [`docs/ARCHITECTURE.md`](docs/ARCHITECTURE.md) | 4-tier neuro-symbolic architecture, QNX OS 8.0 primitives (`SCHED_FIFO`/`RUNMASK`/`resmgr_attach`), dataflow, and composable submodules |
| [`docs/DEVELOPER_GUIDE.md`](docs/DEVELOPER_GUIDE.md) | File roles, Cockpit UI ↔ `apex_mock_bridge.py` (`:9092`) ↔ QNX QEMU wiring, and demo/verification commands |
| [`docs/QNX_SETUP.md`](docs/QNX_SETUP.md) | QNX SDP 8.0, QEMU/KVM, `qnxuser` SSH key & `sudo -n`, `SmolVLM-256M`, `Qwen3.5-2B`, and `ladecided` setup |
| [`implementation-plan.md`](implementation-plan.md) | Low-level design & build architecture (QNX 8.0 APIs, `SCHED_FIFO` + `RUNMASK` isolation, `/dev/vehicle/*` RMs, SDK/library/Laya wiring, React Cockpit) |
| [`hackathon-entry.md`](hackathon-entry.md) | Automotive & Mobility submission narrative, business value, and QNX OS 8.0 primitive map |
| [`installation-guide.md`](installation-guide.md) | Step-by-step host build, QNX cross-compile, deployed Laya + `llama-server` setup, and Cockpit UI launch |
| [`demo-video.md`](demo-video.md) | `2:55` 3-Act EV Drive 80/20 video script, intro/outro voiceover, OBS layout, and copy-paste recording commands |
| [`submission-images.md`](submission-images.md) | 6 submission screenshots/diagrams with dimensions and captions |
| [`test-plan.md`](test-plan.md) | Verification matrix (`TC-01`–`TC-06`), unit/integration/fault/invariant-rejection tests |
| [`repo.md`](repo.md) | Standalone repository layout and submodule/model matrix for `github.com/KhyatiNinad/qnx-apex-sdv` |

---

## Licence & Notice

Licensed under the Apache License, Version 2.0. See [LICENSE](LICENSE) and [NOTICE](NOTICE).

> **Trademark Notice:** `"QNX"` is a descriptive term only. This project is not affiliated with, sponsored by, or endorsed by BlackBerry Limited or QNX Software Systems.  
> **Timing Caveat:** All timing figures are **Grade C — QEMU Emulated** software-emulation results only. No hardware benchmarks are claimed; results on real QNX hardware will differ.
