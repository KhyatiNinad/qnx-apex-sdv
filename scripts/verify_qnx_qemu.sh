#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT_DIR="$(cd "$SCRIPT_DIR/.." && pwd)"
cd "$ROOT_DIR"

SSH_KEY_OPT=""
if [ -f "$HOME/.ssh/qnx-target" ]; then
  SSH_KEY_OPT="-i $HOME/.ssh/qnx-target"
fi

echo "[verify] Creating /tmp/apex_verify on QNX QEMU (127.0.0.1:2222)..."
ssh $SSH_KEY_OPT -o BatchMode=yes -p 2222 root@127.0.0.1 'mkdir -p /tmp/apex_verify'

scp $SSH_KEY_OPT -q -P 2222 \
  build-qnx/vehicle_rm \
  build-qnx/coolant_pump_drv \
  build-qnx/sim_telemetry \
  build-qnx/laya_router \
  build-qnx/vlm_worker \
  build-qnx/apex_agents \
  build-qnx/tests/unit/test_apex_core \
  build-qnx/test_e2e_3acts \
  qnx_runtime/configs/apex_policy.yaml \
  root@127.0.0.1:/tmp/apex_verify/

ssh $SSH_KEY_OPT -o BatchMode=yes -p 2222 root@127.0.0.1 '
  set -e
  echo "=== 1. QNX UNAME ==="
  uname -a

  echo "=== 2. QNX UNIT & E2E TESTS ==="
  /tmp/apex_verify/test_apex_core
  /tmp/apex_verify/test_e2e_3acts /tmp/apex_verify/apex_policy.yaml

  echo "=== 3. LAUNCH vehicle_rm ON CORE 0 (SCHED_FIFO 50) ==="
  on -C 0 -p 50f /tmp/apex_verify/vehicle_rm --pump-bin /tmp/apex_verify/coolant_pump_drv >/tmp/apex_verify/rm.log 2>&1 &
  RM_PID=$!
  sleep 0.5
  ls -l /dev/vehicle/
  cat /dev/vehicle/state
  cat /dev/vehicle/thermal
  cat /dev/vehicle/rules
  cat /dev/vehicle/events
  pidin -F "%a %b %N %p %r" | grep vehicle_rm

  echo "=== 4. TIER 1 / 2A / 2B NATIVE QNX SMOKE ==="
  /tmp/apex_verify/laya_router --demo
  /tmp/apex_verify/vlm_worker --allow-stub
  /tmp/apex_verify/apex_agents --demo --policy /tmp/apex_verify/apex_policy.yaml

  echo "=== 5. CLEANUP ==="
  kill $RM_PID 2>/dev/null || true
'
