#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT_DIR="$(cd "$SCRIPT_DIR/.." && pwd)"
cd "$ROOT_DIR"

SSH_KEY_OPT=""
if [ -f "$HOME/.ssh/qnx-target" ]; then
  SSH_KEY_OPT="-i $HOME/.ssh/qnx-target"
fi

TARGET_MODEL_DIR="${TARGET_MODEL_DIR:-/data/home/qnxuser/models}"
HOST_MODEL_DIR="${HOST_MODEL_DIR:-$ROOT_DIR/models}"

# Auto-detect working SSH user (qnxuser first per QSTI default, fallback to root)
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

GGUF_FILE="SmolVLM-256M-Instruct-Q8_0.gguf"
MMPROJ_FILE="mmproj-SmolVLM-256M-Instruct-f16.gguf"
BASE_URL="https://huggingface.co/ggml-org/SmolVLM-256M-Instruct-GGUF/resolve/main"

echo "[smol-preflight] Checking $TARGET_MODEL_DIR on QNX QEMU (${SSH_USER}@127.0.0.1:2222)..."
ssh $SSH_KEY_OPT -o BatchMode=yes -p 2222 "${SSH_USER}@127.0.0.1" "mkdir -p '$TARGET_MODEL_DIR'"

NEED_GGUF=$(ssh $SSH_KEY_OPT -o BatchMode=yes -p 2222 "${SSH_USER}@127.0.0.1" "[ -s '$TARGET_MODEL_DIR/$GGUF_FILE' ] && echo no || echo yes")
NEED_MMPROJ=$(ssh $SSH_KEY_OPT -o BatchMode=yes -p 2222 "${SSH_USER}@127.0.0.1" "[ -s '$TARGET_MODEL_DIR/$MMPROJ_FILE' ] && echo no || echo yes")

mkdir -p "$HOST_MODEL_DIR"

if [ "$NEED_GGUF" = "yes" ]; then
  if [ ! -s "$HOST_MODEL_DIR/$GGUF_FILE" ]; then
    echo "[smol-preflight] Downloading $GGUF_FILE from HuggingFace..."
    curl -L --fail --progress-bar -o "$HOST_MODEL_DIR/$GGUF_FILE" "$BASE_URL/$GGUF_FILE"
  fi
  echo "[smol-preflight] Copying $GGUF_FILE -> QNX:$TARGET_MODEL_DIR/"
  scp $SSH_KEY_OPT -P 2222 "$HOST_MODEL_DIR/$GGUF_FILE" "${SSH_USER}@127.0.0.1:$TARGET_MODEL_DIR/"
else
  echo "[smol-preflight] $GGUF_FILE already present on QNX QEMU."
fi

if [ "$NEED_MMPROJ" = "yes" ]; then
  if [ ! -s "$HOST_MODEL_DIR/$MMPROJ_FILE" ]; then
    echo "[smol-preflight] Downloading $MMPROJ_FILE from HuggingFace..."
    curl -L --fail --progress-bar -o "$HOST_MODEL_DIR/$MMPROJ_FILE" "$BASE_URL/$MMPROJ_FILE"
  fi
  echo "[smol-preflight] Copying $MMPROJ_FILE -> QNX:$TARGET_MODEL_DIR/"
  scp $SSH_KEY_OPT -P 2222 "$HOST_MODEL_DIR/$MMPROJ_FILE" "${SSH_USER}@127.0.0.1:$TARGET_MODEL_DIR/"
else
  echo "[smol-preflight] $MMPROJ_FILE already present on QNX QEMU."
fi

echo "[smol-preflight] Verifying weights & llama-server binary on QNX QEMU..."
ssh $SSH_KEY_OPT -o BatchMode=yes -p 2222 "${SSH_USER}@127.0.0.1" "
  set -e
  ls -lh '$TARGET_MODEL_DIR/$GGUF_FILE' '$TARGET_MODEL_DIR/$MMPROJ_FILE'
  command -v llama-server >/dev/null 2>&1 || { echo '[smol-preflight] ERROR: llama-server not installed (run: apk add llama.cpp)'; exit 1; }
  echo '[smol-preflight] Testing llama-server startup with SmolVLM (:18080)...'
  llama-server -m '$TARGET_MODEL_DIR/$GGUF_FILE' --mmproj '$TARGET_MODEL_DIR/$MMPROJ_FILE' \
    --no-mmap --no-warmup --jinja -c 1024 -t 4 -np 1 --image-max-tokens 64 \
    --host 127.0.0.1 --port 18080 >/tmp/smol_preflight.log 2>&1 &
  LPID=\$!
  OK=0
  for i in 1 2 3 4 5 6 7 8 9 10; do
    if curl -sf http://127.0.0.1:18080/health | grep -q ok; then
      OK=1
      break
    fi
    sleep 1
  done
  kill \$LPID 2>/dev/null || true
  wait \$LPID 2>/dev/null || true
  if [ \"\$OK\" -ne 1 ]; then
    echo '[smol-preflight] ERROR: llama-server health check failed. Log:'
    cat /tmp/smol_preflight.log
    exit 1
  fi
  echo '[smol-preflight] PASS: SmolVLM-256M-Instruct + mmproj verified on QNX OS 8.0 QEMU.'
"
