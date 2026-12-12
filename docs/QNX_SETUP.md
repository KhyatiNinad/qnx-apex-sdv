# QNX OS 8.0 Environment & Model Setup (`qnx-apex-sdv`)

> **Target:** QNX OS 8.0 (SDP 8.0.0 `qnx800`) on QEMU `x86_64` with KVM (`QSTI` image) or `aarch64le`  
> **Host:** Windows 10/11 + WSL2 Ubuntu 24.04

This guide is self-contained and covers everything required to go from a clean Windows/WSL2 host to a running QNX OS 8.0 QEMU target with `qnxuser` SSH, `sudo -n`, `llama.cpp` / `onnxruntime` APKs, `SmolVLM-256M` / `Qwen3.5-2B`, and `ladecided`.

---

## 1. System Requirements & QNX SDP 8.0 License

- Windows 10 (recent build) or Windows 11 with hardware virtualization enabled in BIOS/UEFI (Intel VT-x or AMD-V)
- ~30 GB free disk space, 16 GB RAM recommended (QEMU uses 8 GB)
- **myQNX Account & License:**
  1. Open the **QNX Everywhere** portal on [qnx.com](https://www.qnx.com/) and create a **myQNX** account.
  2. Request the **non-commercial QNX SDP 8.0 license** (license key arrives by email).
  3. Log in at `qnx.com` and download **QNX Software Center for Linux hosts** (`qnx-setup-<version>-linux.run`).

---

## 2. Install WSL2 + Ubuntu 24.04

In **PowerShell (Administrator)**:

```powershell
wsl --install -d Ubuntu-24.04
wsl -l -v   # Confirm Ubuntu-24.04 shows VERSION 2
```

---

## 3. Install QNX Software Center & QNX SDP 8.0 (Inside WSL2)

Copy the `.run` installer into Ubuntu and install QNX Software Center, then install `qnx800` into `~/qnx800`:

```bash
cd "$HOME"
cp /mnt/c/Users/<windows-user>/Downloads/qnx-setup-<version>-linux.run .
chmod +x qnx-setup-<version>-linux.run
./qnx-setup-<version>-linux.run

export USER_NAME="your-myqnx-username"
export PASSWORD="your-myqnx-password"
export LICENSE_KEY="your-license-key"

~/qnx/qnxsoftwarecenter/qnxsoftwarecenter_clt \
  -myqnx.user "$USER_NAME" \
  -myqnx.password "$PASSWORD" \
  -cleanInstall \
  -mirrorBaseline qnx800 \
  -installBaseline com.qnx.qnx800 \
  -destination ~/qnx800
```

Verify the toolchain in every new shell (or add `source ~/qnx800/qnxsdp-env.sh` to `~/.bashrc`):

```bash
source ~/qnx800/qnxsdp-env.sh
qcc -V
```

---

## 4. Install QEMU/KVM & Boot the QNX 8.0 QSTI Image

1. **Install QEMU + KVM** in WSL2 Ubuntu:
   ```bash
   sudo apt update
   sudo apt install -y qemu-system-x86 bridge-utils net-tools libvirt-clients libvirt-daemon-system
   sudo usermod -aG kvm "$USER"
   ```
   Restart your WSL2 terminal so the `kvm` group membership takes effect.

2. **Unpack the QSTI image** and create `run-qsti-8g-fast.sh` (forwarding SSH `2222`, Cockpit WebSocket `9092`, VLM `:8080`, and Laya `:8081`):
   ```bash
   source ~/qnx800/qnxsdp-env.sh
   cd ~/qnx800/images/qemu
   ./unpack_qemu_image.sh

   cd ~/qnx800/images/qemu/qemu
   cat << 'EOF' > run-qsti-8g-fast.sh
   #!/usr/bin/env bash
   qemu-system-x86_64 \
     -smp 6,sockets=1,cores=6,threads=1 \
     --enable-kvm \
     --cpu host,host-phys-bits-limit=39 \
     -m 8G \
     -drive file=output/disk-qemu.vmdk,if=ide,id=drv0,cache=writeback,aio=threads \
     -netdev user,id=net0,hostfwd=tcp::2222-:22,hostfwd=tcp::9092-:9092,hostfwd=tcp::8080-:8080,hostfwd=tcp::8081-:8081 \
     -device virtio-net-pci,netdev=net0,mac=52:54:00:cf:bf:ed \
     -pidfile output/qemu.pid \
     -kernel output/ifs.bin \
     -serial mon:stdio \
     -object rng-random,filename=/dev/urandom,id=rng0 \
     -device virtio-rng-pci,rng=rng0 \
     -vga none \
     -device virtio-vga-gl \
     -display sdl,gl=on
   EOF
   chmod +x run-qsti-8g-fast.sh
   ./run-qsti-8g-fast.sh
   ```

---

## 5. Passwordless `qnxuser` SSH Key & `sudo -n`

`scripts/verify_qnx_qemu.sh`, `scripts/fetch_smolvlm_qemu.sh`, and `scripts/apex_mock_bridge.py` expect passwordless SSH on `127.0.0.1:2222` (preferring `~/.ssh/qnx-target` and `qnxuser`, with fallback to `root`) and non-interactive `sudo -n` for `on -C`/`on -p` and `slay` inside QNX:

```bash
# 1. Generate dedicated target key (if not already present)
ssh-keygen -t ed25519 -f ~/.ssh/qnx-target -N ""

# 2. Install public key on QNX QEMU
ssh-copy-id -i ~/.ssh/qnx-target.pub -p 2222 qnxuser@127.0.0.1

# 3. Verify passwordless SSH + non-interactive sudo
ssh -i ~/.ssh/qnx-target -o BatchMode=yes -p 2222 qnxuser@127.0.0.1 \
  "uname -a && sudo -n id"
```

> **Tip:** If `sudo -n id` prompts for a password on QNX, add `qnxuser ALL=(ALL) NOPASSWD: ALL` to `/etc/sudoers` as `root` on the QNX target.

---

## 6. Official QNX 8.0 APKs (`llama.cpp` & `onnxruntime`)

Inside QNX OS 8.0 QEMU, install the official QNX APKs (do **not** compile `llama.cpp` or `onnxruntime` from source):

```sh
apk update && apk add llama.cpp onnxruntime
command -v llama-server
```

---

## 7. Model Setup (`SmolVLM-256M`, `Qwen3.5-2B`, & `Laya 421M`)

Model weights are stored on QNX target storage (`/data/home/qnxuser/models` or `/data/models`) and are never committed to git.

### Option A: Automated `SmolVLM-256M-Instruct` Preflight (Default `<5s` QEMU Demo)

Run from the repository root on WSL2:

```bash
bash scripts/fetch_smolvlm_qemu.sh
```

This script:
- Checks `/data/home/qnxuser/models/` on QNX QEMU for `SmolVLM-256M-Instruct-Q8_0.gguf` and `mmproj-SmolVLM-256M-Instruct-f16.gguf`.
- Downloads missing files from `ggml-org/SmolVLM-256M-Instruct-GGUF` into `models/` and `scp`s them to QNX QEMU.
- Starts a temporary `llama-server` on `:18080` and verifies `http://127.0.0.1:18080/health` returns `ok`.

### Option B: `Qwen3.5-2B` (Higher-Capacity VLM)

To switch `init_apex_rt.sh` to `Qwen3.5-2B`, place `Qwen3.5-2B-UD-Q4_K_XL.gguf` and `mmproj-F16.gguf` in `/data/home/qnxuser/models/` (or `/data/models/`) and launch with:

```sh
VLM_MODEL=qwen3.5-2b sh /tmp/apex_verify/init_apex_rt.sh
```

### Deployed Laya 421M (`ladecided`)

Tier 1 `laya_router` queries `ladecided` on `http://127.0.0.1:8081/v1/systemone` (backed by `model_fp16.onnx` + `model_fp16.onnx_data` from `onnx-community/laya-typed-decisions-ONNX` and `/tmp/decision_manifest.yaml` if present). `init_apex_rt.sh` pins `ladecided` to Core `1` at `SCHED_FIFO` prio `39`:

```sh
sudo -n on -C 1 -p 39f ladecided --serve-http 8081 --http-host 127.0.0.1 &
curl -s http://127.0.0.1:8081/v1/models && echo ""
```

*(If `ladecided` is not on the target, `init_apex_rt.sh` logs a notice and `laya_router` falls back to local `libladecide`.)*

---

## 8. Troubleshooting

- **No KVM in WSL2:** If `/dev/kvm` does not exist, QEMU falls back to slow software emulation. Verify hardware virtualization is enabled in BIOS/UEFI and nested virtualization is available.
- **Permission denied on `/dev/kvm`:** Confirm your user is in the `kvm` group (`groups`) and restart WSL2 after `sudo usermod -aG kvm "$USER"`.
- **Slow builds:** Keep repositories, `~/qnx800`, and build directories inside the WSL2 Linux filesystem (`~/`), not under `/mnt/c/`.

---

> **Trademark Notice:** `"QNX"` is a descriptive term only. This project is not affiliated with, sponsored by, or endorsed by BlackBerry Limited or QNX Software Systems.
