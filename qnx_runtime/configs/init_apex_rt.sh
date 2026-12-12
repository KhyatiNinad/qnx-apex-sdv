#!/bin/sh
# QNX Apex-SDV — QNX OS 8.0 Real-Time Isolation Bootstrap
# Uses SCHED_FIFO/SCHED_RR + explicit CPU core pinning (on -C / on -R).
# Note: APS (aps) is discontinued in QNX OS 8.0 and is NOT used.
set -e

APEX_BIN_DIR="${APEX_BIN_DIR:-/opt/apex/bin}"
APEX_CFG_DIR="${APEX_CFG_DIR:-/opt/apex/configs}"
VLM_MODEL="${VLM_MODEL:-smol}" # Configurable: "smol" (default for <5s QEMU demo) | "qwen3.5-2b"

if [ -z "${MODEL_DIR:-}" ]; then
    if [ -d "/data/home/qnxuser/models" ]; then
        MODEL_DIR="/data/home/qnxuser/models"
    else
        MODEL_DIR="/data/models"
    fi
fi

# Resolve VLM GGUF + mmproj + tuned llama-server flags from VLM_MODEL (or explicit VLM_GGUF/VLM_MMPROJ)
case "$VLM_MODEL" in
    smol|smolvlm|SmolVLM)
        VLM_GGUF="${VLM_GGUF:-$MODEL_DIR/SmolVLM-256M-Instruct-Q8_0.gguf}"
        VLM_MMPROJ="${VLM_MMPROJ:-$MODEL_DIR/mmproj-SmolVLM-256M-Instruct-f16.gguf}"
        VLM_ARGS="--no-mmap --no-warmup --chat-template chatml -c 1024 -t 4 -np 1 --image-max-tokens 64"
        ;;
    qwen|qwen3.5|qwen3.5-2b|Qwen3.5-2B)
        VLM_GGUF="${VLM_GGUF:-$MODEL_DIR/Qwen3.5-2B-UD-Q4_K_XL.gguf}"
        VLM_MMPROJ="${VLM_MMPROJ:-$MODEL_DIR/mmproj-F16.gguf}"
        VLM_ARGS="--jinja -c 8192 -t 4 -np 1 --image-max-tokens 256"
        ;;
    *)
        echo "[init_apex_rt] Unknown VLM_MODEL='$VLM_MODEL' (use 'smol' or 'qwen3.5-2b', or set VLM_GGUF/VLM_MMPROJ)" >&2
        exit 1
        ;;
esac

# Detect vCPU count to select AI core (Core 2+ when available; vlm_worker/apex_agents also widen to 0x3C via RUNMASK)
NUM_CPUS=$(pidin info 2>/dev/null | awk '/Processor/ {cnt++} END {print cnt+0}')
if [ "$NUM_CPUS" -ge 3 ] 2>/dev/null; then
    AI_CPU="2"
elif [ "$NUM_CPUS" -ge 2 ] 2>/dev/null; then
    AI_CPU="1"
else
    AI_CPU="0"
fi

PRIV=""
if [ "$(id -u)" -ne 0 ]; then
    if command -v sudo >/dev/null 2>&1; then
        PRIV="sudo -n"
    elif command -v doas >/dev/null 2>&1; then
        PRIV="doas"
    fi
fi

echo "[init_apex_rt] Starting QNX Apex-SDV (CPUs=$NUM_CPUS, AI_CPU=$AI_CPU, VLM_MODEL=$VLM_MODEL)"

# Tier 0: Hard-RT /dev/vehicle/* Resource Manager (Core 0, SCHED_FIFO prio 50) + coolant_pump_drv
$PRIV on -C 0 -p 50f "$APEX_BIN_DIR/vehicle_rm" --pump-bin "$APEX_BIN_DIR/coolant_pump_drv" >/tmp/vehicle_rm.log 2>&1 &
echo "[TIER 0] Core 0 · SCHED_FIFO 50 · vehicle_rm (/dev/vehicle/*) pid=$!"
sleep 0.5
"$APEX_BIN_DIR/coolant_pump_drv" >/tmp/coolant_pump.log 2>&1 &
echo "[TIER 0] coolant_pump_drv pid=$!"

# Tier 1: Deployed Laya 421M (Core 1, SCHED_FIFO prio 39 — prevents priority inversion)
LADECIDED_BIN=""
if command -v ladecided >/dev/null 2>&1; then
    LADECIDED_BIN="$(command -v ladecided)"
elif [ -x "$APEX_BIN_DIR/ladecided" ]; then
    LADECIDED_BIN="$APEX_BIN_DIR/ladecided"
elif [ -x "/tmp/ladecided" ]; then
    LADECIDED_BIN="/tmp/ladecided"
fi
if [ -n "$LADECIDED_BIN" ]; then
    LADECIDED_FLAGS="--serve-http 8081 --http-host 127.0.0.1"
    if [ -f "/tmp/decision_manifest.yaml" ]; then
        LADECIDED_FLAGS="$LADECIDED_FLAGS --manifest /tmp/decision_manifest.yaml"
    fi
    $PRIV on -C 1 -p 39f "$LADECIDED_BIN" $LADECIDED_FLAGS >/tmp/ladecided.log 2>&1 &
    echo "[TIER 1] Core 1 · SCHED_FIFO 39 · ladecided (:8081, Laya 421M) pid=$!"
else
    echo "[TIER 1] ladecided not found — laya_router using local libladecide"
fi

# Tier 1: Laya System 1 router (Core 1, SCHED_FIFO prio 40) & 100 Hz plant (Core 1, SCHED_FIFO prio 38)
$PRIV on -C 1 -p 40f "$APEX_BIN_DIR/laya_router" --laya-url http://127.0.0.1:8081/v1/systemone &
echo "[TIER 1] Core 1 · SCHED_FIFO 40 · laya_router pid=$!"
$PRIV on -C 1 -p 38f "$APEX_BIN_DIR/sim_telemetry" >/tmp/sim_telemetry.log 2>&1 &
echo "[TIER 1] Core 1 · SCHED_FIFO 38 · sim_telemetry (100 Hz EV plant) pid=$!"

# Tier 2A: Local Quantized VLM Server & VLM Worker (Pinned off Core 0/1 via on -C, SCHED_RR prio 10)
if command -v llama-server >/dev/null 2>&1 && [ -f "$VLM_GGUF" ] && [ -f "$VLM_MMPROJ" ]; then
    # shellcheck disable=SC2086
    on -p 10r llama-server \
        -m "$VLM_GGUF" \
        --mmproj "$VLM_MMPROJ" \
        $VLM_ARGS \
        --host 127.0.0.1 --port 8080 >/tmp/llama_server.log 2>&1 &
    echo "[TIER 2A] SCHED_RR 10 (4 threads) · llama-server (:8080, $VLM_MODEL) pid=$!"
    for _i in 1 2 3 4 5 6 7 8 9 10 11 12; do
        if curl -sf http://127.0.0.1:8080/health >/dev/null 2>&1; then
            echo "[TIER 2A] llama-server :8080 healthy."
            break
        fi
        sleep 1
    done
else
    echo "[TIER 2A] Note: llama-server or VLM weights not found ($VLM_GGUF); skipping llama-server."
fi

on -C "$AI_CPU" -p 10r "$APEX_BIN_DIR/vlm_worker" --server 127.0.0.1:8080 &
echo "[TIER 2A] Core $AI_CPU+ · SCHED_RR 10 · vlm_worker (qnx-vlm-pipeline) pid=$!"

# Tier 2B: ReAct Orchestrator + PitWall/WrenchOS/TorqueForge (Pinned off Core 0/1 via on -C, SCHED_RR prio 12)
if on -C "$AI_CPU" -p 12r "$APEX_BIN_DIR/apex_agents" --demo --policy "$APEX_CFG_DIR/apex_policy.yaml"; then
    touch /tmp/apex_agents_armed.flag
fi
echo "[TIER 2B] Core $AI_CPU+ · SCHED_RR 12 · apex_agents (PitWall|WrenchOS|TorqueForge) armed."

echo "[init_apex_rt] All QNX Apex-SDV tiers launched."
