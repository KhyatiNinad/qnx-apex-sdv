# Installation & Build Guide — QNX Apex-SDV (`qnx-apex-sdv`)

> **Target:** QNX OS 8.0 (SDP 8.0.0) on QEMU `x86_64` KVM (`QSTI` image) or `aarch64le`  
> **Prerequisites:** See [`docs/QNX_SETUP.md`](docs/QNX_SETUP.md) for WSL2, QNX SDP 8.0, QEMU/KVM, `qnxuser` SSH, `sudo -n`, APK installation, and model setup.

---

## 1. Clone with Submodules

```bash
git clone --recurse-submodules https://github.com/KhyatiNinad/qnx-apex-sdv.git
cd qnx-apex-sdv
```

*(If already cloned without submodules: `git submodule update --init --recursive`.)*

---

## 2. QNX Target Prerequisites (Inside QNX OS 8.0 QEMU)

Install the official QNX 8.0 APKs (never compile `llama.cpp` or `onnxruntime` from source):

```sh
# On QNX OS 8.0 target
apk update && apk add llama.cpp onnxruntime
```

Download quantized models onto QNX target storage (`/data/home/qnxuser/models/` or `/data/models/`, never committed to git):
- **VLM (`qnx-vlm-pipeline` / `llama-server --mmproj`, configurable via `VLM_MODEL`):**
  - `VLM_MODEL=smol` *(default, `<5s` QEMU CPU)*: `SmolVLM-256M-Instruct-Q8_0.gguf` + `mmproj-SmolVLM-256M-Instruct-f16.gguf`
  - `VLM_MODEL=qwen3.5-2b`: `Qwen3.5-2B-UD-Q4_K_XL.gguf` + `mmproj-F16.gguf`
- **Deployed Laya 421M (`qnx-decision-inference` / `ladecided`):** `model_fp16.onnx` + `model_fp16.onnx_data` (from `onnx-community/laya-typed-decisions-ONNX`)

---

## 3. Host Build & Unit/Integration Tests (`g++` / `gcc`)

```bash
cmake --preset host-release
cmake --build build-host -j
ctest --test-dir build-host --output-on-failure
```

*(Run `cmake --preset host-asan` for AddressSanitizer + UBSan verification.)*

---

## 4. QNX OS 8.0 Cross-Compile (`x86_64` & `aarch64le`)

```bash
source ~/qnx800/qnxsdp-env.sh

cmake --preset qnx-x86_64
cmake --build build-qnx -j
```

*(Use `--preset qnx-aarch64le` for Raspberry Pi 4/5 / ARM64 targets.)*

---

## 5. Start Deployed Services & QNX Apex-SDV Runtime on QNX QEMU

Forward SSH (`2222`) and Cockpit WebSocket (`9092`) when launching QEMU, then start:

1. **Tier 2A `llama-server` (`:8080`, pinned to AI cores `2–5` on 6-vCPU QEMU via `on -R 0x3C`, or `0x0C` on 4-vCPU QEMU):**
   *(Default `VLM_MODEL=smol` for `<5s` QEMU CPU inference; pass `VLM_MODEL=qwen3.5-2b` to `init_apex_rt.sh` to switch.)*
   ```sh
   on -R 0x3C -p 10r llama-server -m /data/home/qnxuser/models/SmolVLM-256M-Instruct-Q8_0.gguf \
     --mmproj /data/home/qnxuser/models/mmproj-SmolVLM-256M-Instruct-f16.gguf \
     --no-mmap --no-warmup --jinja -c 1024 -t 4 -np 1 --image-max-tokens 64 \
     --host 127.0.0.1 --port 8080 &
   ```
2. **Tier 1 Deployed Laya (`ladecided` on `:8081`, pinned to Core `1` at `SCHED_FIFO` prio `39` to prevent priority inversion):**
   ```sh
   on -C 1 -p 39f ladecided --serve-http 8081 --model /data/models/laya-421m-fp16 &
   ```
3. **QNX Apex-SDV QNX Runtime (`vehicle_rm`, `sim_telemetry`, `laya_router`, `vlm_worker`, `apex_agents`, `apex_bridge`):**
   ```sh
   sh /opt/apex/init_apex_rt.sh
   ```

---

## 6. Launch Host Cockpit UI (`ui/`)

```bash
cd ui
npm install
npm run dev
```

Open `http://127.0.0.1:5173`. Toggle **QNX QEMU: LIVE** (`ws://127.0.0.1:9092/apex`) when connected to QEMU, or run in **LOCAL SIM MODE** for offline UI preview.
