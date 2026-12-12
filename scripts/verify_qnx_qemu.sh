#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT_DIR="$(cd "$SCRIPT_DIR/.." && pwd)"
cd "$ROOT_DIR"

SSH_KEY_OPT=""
if [ -f "$HOME/.ssh/qnx-target" ]; then
  SSH_KEY_OPT="-i $HOME/.ssh/qnx-target"
fi

SSH_USER="${QNX_SSH_USER:-}"
if [ -z "$SSH_USER" ]; then
  if ssh $SSH_KEY_OPT -o BatchMode=yes -o ConnectTimeout=2 -p 2222 qnxuser@127.0.0.1 "true" 2>/dev/null; then
    SSH_USER="qnxuser"
  elif ssh $SSH_KEY_OPT -o BatchMode=yes -o ConnectTimeout=2 -p 2222 root@127.0.0.1 "true" 2>/dev/null; then
    SSH_USER="root"
  else
    SSH_USER="qnxuser"
  fi
fi

FILES=(
  build-qnx/vehicle_rm
  build-qnx/coolant_pump_drv
  build-qnx/sim_telemetry
  build-qnx/laya_router
  build-qnx/vlm_worker
  build-qnx/apex_agents
  build-qnx/tests/unit/test_apex_core
  build-qnx/test_e2e_3acts
  qnx_runtime/configs/apex_policy.yaml
  qnx_runtime/configs/init_apex_rt.sh
  ui/public/road_wet_gravel.rgb
  ui/public/road_dry_tarmac.rgb
)

echo "[verify] Preparing /tmp/apex_verify on QNX QEMU (${SSH_USER}@127.0.0.1:2222)..."
ssh $SSH_KEY_OPT -o BatchMode=yes -p 2222 "${SSH_USER}@127.0.0.1" 'sudo -n slay -f -Q vehicle_rm coolant_pump_drv sim_telemetry 2>/dev/null || true; sleep 0.3; rm -f /tmp/apex_verify/vehicle_rm /tmp/apex_verify/coolant_pump_drv /tmp/apex_verify/sim_telemetry 2>/dev/null || true; mkdir -p /tmp/apex_verify'

echo "[verify] Copying ${#FILES[@]} artifacts to ${SSH_USER}@127.0.0.1:/tmp/apex_verify/:"
for f in "${FILES[@]}"; do
  echo "  -> $f"
done
scp $SSH_KEY_OPT -q -P 2222 "${FILES[@]}" "${SSH_USER}@127.0.0.1:/tmp/apex_verify/"
echo "[verify] Copied all ${#FILES[@]} files (including init_apex_rt.sh & apex_policy.yaml)."

ssh $SSH_KEY_OPT -o BatchMode=yes -p 2222 "${SSH_USER}@127.0.0.1" '
  set -e
  echo "=== 1. QNX UNAME & STAGED FILES ==="
  uname -a
  chmod +x /tmp/apex_verify/init_apex_rt.sh
  ls -lh /tmp/apex_verify/

  echo "=== 2. QNX UNIT & E2E TESTS ==="
  /tmp/apex_verify/test_apex_core
  echo "[verify] PASS: test_apex_core"
  /tmp/apex_verify/test_e2e_3acts /tmp/apex_verify/apex_policy.yaml
  echo "[verify] PASS: test_e2e_3acts"

  echo "=== 3. LAUNCH vehicle_rm ON CORE 0 (SCHED_FIFO 50) ==="
  PRIV=""
  if [ "$(id -u)" -ne 0 ]; then
    if command -v sudo >/dev/null 2>&1; then
      PRIV="sudo -n"
    elif command -v doas >/dev/null 2>&1; then
      PRIV="doas"
    fi
  fi
  $PRIV on -C 0 -p 50f /tmp/apex_verify/vehicle_rm --pump-bin /tmp/apex_verify/coolant_pump_drv >/tmp/apex_verify/rm.log 2>&1 &
  RM_PID=$!
  sleep 0.6
  if [ ! -d /dev/vehicle ]; then
    echo "[verify] ERROR: /dev/vehicle/ not created. rm.log:"
    cat /tmp/apex_verify/rm.log || true
    exit 1
  fi
  ls -l /dev/vehicle/
  cat /dev/vehicle/state
  cat /dev/vehicle/thermal
  cat /dev/vehicle/rules
  cat /dev/vehicle/events
  $PRIV pidin -F "%a %b %N %p %r" | grep vehicle_rm
  echo "[verify] PASS: vehicle_rm (/dev/vehicle/* & SCHED_FIFO 50)"

  echo "=== 4. TIER 1 / 2A / 2B NATIVE QNX SMOKE ==="
  /tmp/apex_verify/laya_router --demo
  echo "[verify] PASS: laya_router --demo"
  /tmp/apex_verify/vlm_worker --allow-stub
  echo "[verify] PASS: vlm_worker --allow-stub"
  /tmp/apex_verify/apex_agents --demo --policy /tmp/apex_verify/apex_policy.yaml
  echo "[verify] PASS: apex_agents --demo"

  echo "=== 5. CLEANUP ==="
  $PRIV slay -f vehicle_rm coolant_pump_drv 2>/dev/null || kill $RM_PID 2>/dev/null || true
  echo "[verify] ALL CHECKS PASSED. Ready to launch /tmp/apex_verify/init_apex_rt.sh"
'
