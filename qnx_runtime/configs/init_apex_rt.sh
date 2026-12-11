#!/bin/sh
# QNX Apex-SDV — QNX OS 8.0 Real-Time Isolation Bootstrap
# Uses SCHED_FIFO/SCHED_RR + explicit CPU core pinning (on -C / on -R).
# Note: APS (aps) is discontinued in QNX OS 8.0 and is NOT used.
set -e

APEX_BIN_DIR="${APEX_BIN_DIR:-/opt/apex/bin}"
APEX_CFG_DIR="${APEX_CFG_DIR:-/opt/apex/configs}"
MODEL_DIR="${MODEL_DIR:-/data/models}"

# Detect vCPU count to build AI core mask (Cores 2..(N-1); default 0x3C for 6-vCPU, 0x0C for 4-vCPU)
NUM_CPUS=$(pidin info 2>/dev/null | awk '/CPU/ {cnt++} END {print cnt+0}')
if [ "$NUM_CPUS" -ge 6 ] 2>/dev/null; then
    AI_MASK="0x3C"
elif [ "$NUM_CPUS" -ge 4 ] 2>/dev/null; then
    AI_MASK="0x0C"
else
    AI_MASK="0x02"
fi

echo "[init_apex_rt] Starting QNX Apex-SDV (CPUs=$NUM_CPUS, AI_MASK=$AI_MASK)"

# Tier 0: Hard-RT /dev/vehicle/* Resource Manager (Core 0, SCHED_FIFO prio 50)
on -C 0 -p 50f "$APEX_BIN_DIR/vehicle_rm" --pump-bin "$APEX_BIN_DIR/coolant_pump_drv" &
sleep 0.4

# Tier 1: Deployed Laya 421M (Core 1, SCHED_FIFO prio 39 — prevents priority inversion)
if command -v ladecided >/dev/null 2>&1; then
    on -C 1 -p 39f ladecided --serve-http 8081 --model "$MODEL_DIR/laya-421m-fp16" &
fi

# Tier 1: Laya System 1 router (Core 1, SCHED_FIFO prio 40) & 100 Hz plant (Core 1, SCHED_FIFO prio 38)
on -C 1 -p 40f "$APEX_BIN_DIR/laya_router" --laya-url http://127.0.0.1:8081/v1/systemone &
on -C 1 -p 38f "$APEX_BIN_DIR/sim_telemetry" &

# Tier 2A: Local Quantized VLM Server & VLM Worker (Pinned off Core 0/1 via on -R, SCHED_RR prio 10)
if command -v llama-server >/dev/null 2>&1 && [ -f "$MODEL_DIR/Qwen3.5-2B-UD-Q4_K_XL.gguf" ]; then
    on -R "$AI_MASK" -p 10r llama-server \
        -m "$MODEL_DIR/Qwen3.5-2B-UD-Q4_K_XL.gguf" \
        --mmproj "$MODEL_DIR/mmproj-F16.gguf" \
        --jinja -c 8192 -t 4 -np 1 --image-max-tokens 256 \
        --host 127.0.0.1 --port 8080 &
    sleep 1.0
fi

on -R "$AI_MASK" -p 10r "$APEX_BIN_DIR/vlm_worker" --server 127.0.0.1:8080 &

# Tier 2B: ReAct Orchestrator + PitWall/WrenchOS/TorqueForge (Pinned off Core 0/1 via on -R, SCHED_RR prio 12)
on -R "$AI_MASK" -p 12r "$APEX_BIN_DIR/apex_agents" --policy "$APEX_CFG_DIR/apex_policy.yaml" &

echo "[init_apex_rt] All QNX Apex-SDV tiers launched."
