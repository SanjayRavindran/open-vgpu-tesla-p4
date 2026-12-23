# `open-vgpu-tesla-p4` — Open-Source Pascal (`GP104` / Tesla P4) R580 KVM vGPU Stack, Pure Wayland/WDDM RDP & Selkies/PixelFlux 10-bit 4:4:4 Toolkit

A dedicated **R580 (`580.196.09-vgpu-kvm` host / `580.196.07` Linux / `582.99` Windows 11)** **50/50 2-VM (`GRID P4-4Q`, 4 GiB VRAM each)** open-source vGPU toolkit featuring X11-stripped Pure Wayland GNOME RDP (`--no-x11 --headless`), Windows 11 WDDM `3.1` RDP, and Selkies + LinuxServer.io PixelFlux (`10-bit` & `4:4:4` `YUV444`) via NVIDIA CDI for **NVIDIA Pascal (`GP104GL` / Tesla P4, `10de:1bb3`)** on our **UEFI Coreboot host (`192.168.1.24`)** and Proxmox VE 8/9.

> [!WARNING]
> **Risk & AI/LLM Notice:** This is experimental systems/kernel software created with extensive assistance from a **Large Language Model (LLM)**. Running out-of-tree kernel modules, patched GPU drivers, or virtualized PCI devices carries risks of kernel panics, BSODs, or data loss. Read [`DISCLAIMER.md`](./DISCLAIMER.md) in full and audit all scripts before use.

> [!NOTE]
> Unstable / work-in-progress clean-room replacements that have not yet reached full parity with the R580 vendor binaries have been isolated under [`experimental/`](./experimental/README.md). Top-level components are **production-stable on R580**. This repository contains **zero proprietary NVIDIA binaries** and **zero passwords**.

---

## R580 Component Classification (4 Groups)

We classify every asset in the R580 (`580.196.09` / `580.196.07` / `582.99`) stack into four groups. A clean-room replacement stays at top level (**Stable**) only when it is **as good as or better than** the vendor binary; anything else lives in [`experimental/`](./experimental/README.md).

### 1. Signed Blobs Still Used (Hardware-Fused or OS-Signed)
- **GP104 `PrivSec = 1` Silicon-Signed Falcon Firmware (`8` entries in [`firmware-blobs/gp104-vgpu-580/BLOB_MANIFEST.json`](./firmware-blobs/gp104-vgpu-580/BLOB_MANIFEST.json))**:
  - **HS (BootROM-verified)**: `ACR_HS` (`acr/gp104_acr_bl`), `SEC2` (`sec2/gp104_sec2_hs`).
  - **LS (WPR1 / `ACR_HS`-verified)**: `PMU`, `FECS`, `GPCCS`, `NVDEC0`, `NVENC0`, `NVENC1`.
  - **On-card VBIOS ROM**: Devinit / HULK apps. Immutable on fused GP104 silicon (`0x4f` / WPR failure on any modification).
- **OS / Digest-Signed Assets**:
  - **Windows 11 `582.99` WHQL (`nvlddmkm.sys` + WDDM UMDs)**: Microsoft WHQL + NVIDIA signed so OVMF UEFI Secure Boot loads natively via `SUBSYS_11D810DE`.
  - **`vgpuConfig.xml` `<digest>` metadata**: Checked by host RM `0xa0810101` (with `0x11D8` injected by [`tools/patch_r580_vgpu_config_xml.py`](./tools/patch_r580_vgpu_config_xml.py)).

### 2. Unsigned Proprietary Binaries Retained in R580 Runtime (AI-Assisted `@rea` Timelines)
See [`docs/10-OPEN-SOURCE-ROADMAP-AND-EFFORT-ESTIMATE.md`](./docs/10-OPEN-SOURCE-ROADMAP-AND-EFFORT-ESTIMATE.md) for full details on each binary:

| Retained Binary | Where It Runs | Why Still Used in R580 | Estimated AI-Assisted `@rea` Timeline to Stable Parity |
| :--- | :--- | :--- | :--- |
| **`libnvidia-encode.so.580.196.07`** | Linux Guest | R580 already has NVENC `13.0`; `experimental/open-nvenc/` lacks B-frames/AQ/lookahead & GPU BL16 swizzle | **1–3 days** (`4–8` sessions) |
| **`libnvidia-vgpu.so.580.196.09`** (`vmiop` plugin) | Host | `experimental/open-vgpu-plugin/` still relies on hybrid fallback for full Linux + Win11 stability | **1–2 weeks** (`12–25` sessions) |
| **Linux Guest `nv-kernel.o_binary`** (`580.196.07`) | Linux Guest | `experimental/open-vgpu-guest/` `overlay_580/` is not yet parity-complete for non-GSP Pascal | **1–2 weeks** (`10–20` sessions) |
| **`libnvcuvid.so.580.196.07`** (`NVDEC`) | Linux Guest | Full-speed HW decode with zero API version gate; low urgency | **1–3 weeks** (`10–20` sessions) |
| **Host `nv-kernel.o_binary`** (`580.196.09`, `0xc85b7` bypass) | Host Kernel | Full non-GSP GP104 Devinit/clock/power/PFIFO/MMU state machine (`experimental/open-host-rm/` is HAL slice only) | **3–6 weeks** (`25–50` sessions, high crash risk) |
| **`libcuda.so`, `libnvidia-ptxjitcompiler.so`, `libnvidia-glcore.so`, `libnvidia-glvkspirv.so`, `libEGL_nvidia.so`** (`~134 MB`) | Linux Guest | Optimizing PTX->SASS & GLSL/SPIR-V compilers; unprivileged userspace | **6–18+ months** (`200+` sessions — **skip by design**; Mesa is the open path) |
| **Windows 11 UMDs & `NVDisplay.Container`** (`nvxdapix.dll` patched) | Win11 Guest | Coupled to WHQL-signed `nvlddmkm.sys` & Windows Code Integrity | **Do not pursue** |

### 3. Open-Source Components in R580 — Stable (Top-Level Production)
All top-level components below are **production-verified** on R580 and equal to or better than the vendor binaries they replace:

| Component | License | Description |
| :--- | :--- | :--- |
| [`nova-vgpu/`](./nova-vgpu/Cargo.toml) | `GPL-2.0` | Standalone safe Rust `open-nvidia-vgpud` daemon: native R580 `NVA081` (`0x1540` B), `vgpuConfig.xml` (12 Tesla P4 profiles), cold-boot `/dev/nvidiactl` node setup, `nvidia-vgpu-vfio` ioctl ABIs, and Falcon validator. |
| [`open-vgxcfg/`](./open-vgxcfg/Makefile) | `MIT` / `GPL-2.0` | Clean-room C `libopen-vgxcfg.so` (`libnvidia-vgxcfg.so.1`): `9/9` `vgxConfig*` exports (`0` byte diff) + fixes NVIDIA's `vgxConfigClose` double-free bug. |
| [`open-xid-logd/`](./open-xid-logd/Makefile) | `MIT` / `GPL-2.0` | Clean-room C `open-nvidia-xid-logd` NVML XID event & 76-char Base64 debugdump daemon. |
| [`open-vgpu-mgr/`](./open-vgpu-mgr/Makefile) | `MIT` / `GPL-2.0` | Clean-room C `open-nvidia-vgpu-mgr` KVM/VFIO `vmiop-env` daemon: `60/60` `vmiop_*` exports (`0` diff), native R580 structs (`0x98` B `SET_VM_NAME`, `0x1538` B `GET_VGPU_TYPE_INFO`, `0x28` B `CREATE_DEVICE`), `msync`-safe VRPC tap. |
| [`open-nvml-smi/`](./open-nvml-smi/Makefile) | `MIT` / `GPL-2.0` | Clean-room C `open-nvidia-smi` CLI & `libopen-nvidia-ml.so` (`libnvidia-ml.so.1`, `109` NVML exports) querying R580 `/dev/nvidiactl` & `/dev/nvidiaN` RM controls. |
| [`open-gridd/`](./open-gridd/CMakeLists.txt) | `MIT` | Clean-room C11 + OpenSSL 3.x Linux NLS/DLS licensing daemon (`/usr/bin/nvidia-gridd`): RSA-2048 JWT `.tok` check, PKCE auth, AES-256-GCM trusted store, native R580 `NV2081` (`0x20810108..0x2081010e`), live-verified on `580.196.07`. |
| [`tools/`](./tools/) & [`scripts/`](./scripts/) | `GPL-2.0` / `MIT` | R580 host DKMS/Proxmox installers, `patch_r580_vgpu_config_xml.py` (`SUBSYS_11D8`), `patch_r580_vfio_bar1_fault.py`, `patch_r580_guest_nv_pci.py` (`10de:1bb3`), pure Wayland `--strip-x11`, Win11 `provision_win11_guest.ps1`, CDI Selkies, and FastAPI-DLS setup. |
| **Upstream / NVIDIA Open Layers** | `MIT` / `GPL-2.0` / `Apache-2.0` | `nvidia-vgpu-vfio.ko` (MIT), `nvidia.ko` open Linux OS shim, `FastAPI-DLS`, KVM/VFIO/QEMU/OVMF/`swtpm`, R580 Wayland/GBM shims (`10_nvidia_wayland.json`, `15_nvidia_gbm.json`), Docker CE + NVIDIA CDI. |
| [`docker-compose.yml`](./docker-compose.yml) & [`rdp/`](./rdp/README.md) | `GPL-2.0` | Selkies PixelFlux `10-bit` & `4:4:4` (`YUV444`) container stack and `.rdp` profiles (`vm-win11.rdp`, `vm-alma.rdp`). |
| [`evidence/`](./evidence/nvenc-gp104-phase0/phase0_summary.json), [`tests/`](./tests/), [`docs/`](./docs/06-R580-LIMITATIONS-AND-VERIFICATION-REPORT.md) | Clean-room / `GPL-2.0` | `rea@6.10.1` (`Ghidra 12.2`) JSON evidence, Python hygiene/unit/live test harnesses, and architecture/operations documentation. |

### 4. Clean-Room Open-Source Replacements — Unstable / Experimental ([`experimental/`](./experimental/README.md))
Moved out of top-level production paths until they reach R580 parity (installable via opt-in flags `--with-experimental`, `--with-open-gridd`, `--with-open-nvenc`):

| Experimental Component | Status vs. R580 Vendor Binary |
| :--- | :--- |
| [`experimental/open-nvenc/`](./experimental/open-nvenc/Makefile) | Standalone NVENC `13.0` (`0xd0`) `libopen-nvidia-encode.so` (`NVC2B7`). Beats PSNR on 5/5 `diff-hw-test` cases, but lacks B-frames/lookahead/AQ/async encode, and has lower 10-bit/ARGB 4:4:4 FPS due to CPU BL16 swizzle. |
| [`experimental/open-vgpu-plugin/`](./experimental/open-vgpu-plugin/Makefile) | Clean-room `libopen-nvidia-vgpu.so` (`47/47` VRPCs + R580 `0x2B.0x13` static info); currently relies on hybrid interposition over `libnvidia-vgpu.so.580.196.09`. |
| [`experimental/open-vgpu-guest/`](./experimental/open-vgpu-guest/Makefile) | Clean-room guest BAR0 `0x8f000` `"VRPC"` client, `59`-VRPC loopback, and `open-gpu-kernel-modules` `overlay/` + `overlay_580/` research. |
| [`experimental/open-host-rm/`](./experimental/open-host-rm/Makefile) | Tier 2B host GP104 HAL slice (WPR1/ACR LSF headers for 8 Falcons, BAR1/BAR2 bringup, 50/50 CHID split); partial slice only. |
| [`experimental/kmods/`](./experimental/kmods/) | Research Linux `7.0+` host `nova_vgpu_mdev.ko` and guest `nova_vgpu_guest.ko` kernel modules. |

---

## Active 2-VM 50/50 R580 Architecture on UEFI Coreboot Host (`192.168.1.24`)

| Machine | LAN IP | CPU / RAM / vGPU Profile | Desktop & Hardware Acceleration Verified |
| :--- | :--- | :--- | :--- |
| **Host (`h61`)** | `192.168.1.24` (`br0`) | Intel Xeon E3-1275 V2 (`4C/8T`), `14 GiB` RAM, **UEFI Coreboot (`df45ea2c49b4-dirty`)** + VT-d (`DMAR`) | Ubuntu 26.04 LTS (`7.0.0-44-generic`), **`580.196.09-vgpu-kvm`** (`0xc85b7` bypass + `vgpuConfig.xml` `0x11D8` + `/opt/nvidia-vgpu-580/` stable open daemons), `fastapi-dls:latest` (`2.0.3`) on `:443`, `GRID P4-4Q` (`nvidia-65`) |
| **`vm-win11`** | `192.168.1.74:3389` (DHCP) / `.65` | `4 vCPU` (50%), `6144 MiB` RAM, **`GRID P4-4Q` (`4096 MiB` VRAM, 50% GPU)** | Windows 11 24H2 Pro, WHQL **`582.99` (`WDDM 3.1`, CUDA `13.0`)** bound natively to `SUBSYS_11D810DE`, `nvxdapix.dll` (`9594600` B) patched via `gridd-unlock-patcher` (**`Licensed`**), hardware `AVC444` RDP (`NVIDIA H.264 Encoder MFT`) |
| **`vm-alma`** | `192.168.1.68:3389`<br>`https://192.168.1.68:3001` | `4 vCPU` (50%), `5120 MiB` RAM, **`GRID P4-4Q` (`4096 MiB` VRAM, 50% GPU)** | AlmaLinux 10.3 (`6.12.0-264.16.1.el10_3.x86_64_v2`), **`580.196.07-grid`** (`nv-pci.c` `10de:1bb3` 2-line open-C patch, `-m=kernel`, **CUDA `13.0`**, **NVENC `13.0`**), X11-stripped **Pure Wayland GNOME `49.5` (`--no-x11 --headless`)**, **`Licensed`** via clean-room `open-gridd` (or `gridd-unlock-patcher` fallback), + **Docker + NVIDIA CDI (`mode = "cdi"`) + Selkies PixelFlux (`NVENC H265 4:4:4 10-bit` / `H264 4:4:4 8-bit`)** |

---

## How to Extract Proprietary Blobs (User-Supplied R580 Installers)

This repository contains **zero proprietary NVIDIA binaries**. Supply the official R580 installers obtained under NVIDIA's license terms and extract them locally into git-ignored `blobs/`:

| Installer | Role | Reference SHA-256 |
| :--- | :--- | :--- |
| `NVIDIA-Linux-x86_64-580.196.09-vgpu-kvm.run` | Host KVM/Proxmox + 8 GP104 Falcon firmware images | `2d9d50815817973cb2da359f40ff2e9e54f0c21851e6698f9c37e83c1df53d20` |
| `NVIDIA-Linux-x86_64-580.196.07-grid.run` | Linux Guest (`nv-pci.c` patched for `10de:1bb3`) | `f4dfeba077f48210a61a2eeec76912a3781419d92d542bbb71d81c15227865ad` |
| `582.99_grid_win10_win11_server2022_server_2025_dch_64bit_international.exe` | Windows 11 Guest (`Display.Driver/nvxdapix.dll` + `nvgridsw.inf`) | `ab38471bf001ee519499ec1e81a7ad4391e78477f477ccfd5688d5bba0afd168` |

```bash
# Extract all three installers into git-ignored blobs/
./scripts/extract_proprietary_blobs.sh \
  --host-run      /path/to/NVIDIA-Linux-x86_64-580.196.09-vgpu-kvm.run \
  --guest-580-run /path/to/NVIDIA-Linux-x86_64-580.196.07-grid.run \
  --win-582-exe   /path/to/582.99_grid_win10_win11_server2022_server_2025_dch_64bit_international.exe

# Or verify/extract ONLY the 8 SHA-256-verified GP104 Falcon images from an unpacked host binary
python3 tools/extract_r580_gp104_falcon_manifest.py \
  --binary blobs/host-580/kernel/nvidia/nv-kernel.o_binary \
  --extract-dir blobs/gp104-vgpu-580
```

Outputs (all git-ignored under `blobs/`):
- `blobs/host-580/` — unpacked `580.196.09-vgpu-kvm` host driver tree (`kernel/`, `libnvidia-vgpu.so.580.196.09`, `vgpuConfig.xml`)
- `blobs/gp104-vgpu-580/` — 8 verified GP104 Falcon `.bin` firmware images, `.desc.bin` descriptors, `.ls_sig.bin` signatures, and `BLOB_MANIFEST.json` (see [`firmware-blobs/gp104-vgpu-580/README.md`](./firmware-blobs/gp104-vgpu-580/README.md))
- `blobs/guest-580/` — unpacked `580.196.07-grid` Linux guest tree with `kernel/nvidia/nv-pci.c` patched for `10de:1bb3`
- `blobs/win-582/` — unpacked Windows 11 `582.99` WHQL `Display.Driver/` (for `nvxdapix.dll` patching via `gridd-unlock-patcher`; requires `7z`)

---

## Streamlined R580 Quick-Start (Host & Guests)

### 1. Host Installation (`580.196.09-vgpu-kvm`, Ubuntu KVM or Proxmox VE 8/9)
```bash
sudo bash scripts/install_open_vgpu.sh \
  --role host \
  --run-file /path/to/NVIDIA-Linux-x86_64-580.196.09-vgpu-kvm.run \
  --with-dls docker \
  --dls-url 192.168.1.24
```
*(Automatically applies `0xc85b7` bypass, runs `tools/patch_r580_vgpu_config_xml.py` for `0x11D8` Tesla P4 profiles, installs `/opt/nvidia-vgpu-580/` stable open daemons + `libnvidia-vgpu.so -> libnvidia-vgpu.so.580.196.09`, and launches FastAPI-DLS `:443`.)*

### 2. Linux Guest Installation (`580.196.07-grid`, Pure Wayland + X11 Strip + CDI)
```bash
sudo bash scripts/provision_linux_vgpu_guest.sh \
  --dls-url https://192.168.1.24 \
  --grid-580-run /path/to/NVIDIA-Linux-x86_64-580.196.07-grid.run \
  --rdp-user zero \
  --rdp-pass '<YOUR_RDP_PASSWORD>' \
  --with-selkies
```
*(Automatically patches `kernel/nvidia/nv-pci.c` for `10de:1bb3`, installs `-m=kernel`, strips NVIDIA X11 artifacts while keeping `10_nvidia_wayland.json` + `15_nvidia_gbm.json`, builds & installs clean-room `open-gridd` as `/usr/bin/nvidia-gridd`, fetches DLS token, sets `GSK_RENDERER=ngl`, configures `--no-x11 --headless` `:3389` RDP, and configures Docker CDI `mode = "cdi"`. Pass `--gridd-patcher <path>` to use the vendor patcher instead, or `--with-open-nvenc` to test `experimental/open-nvenc`.)*

### 3. Windows 11 24H2 Guest Installation (`582.99` WHQL + `nvxdapix.dll` Patch)
```powershell
powershell -ExecutionPolicy Bypass -File scripts\provision_win11_guest.ps1 `
  -DlsUrl https://192.168.1.24 `
  -DriverInstallerPath C:\path\to\582.99_grid_win10_win11_server2022_server_2025_dch_64bit_international.exe `
  -PatchedNvxdapixPath C:\path\to\nvxdapix_patched.dll
```

---

## Automated Tests & Verification

```bash
# Stable Production R580 Components (Rust + C host & guest daemons)
(cd nova-vgpu && cargo test --all-targets)
make -C open-vgxcfg clean all test
make -C open-xid-logd clean all test
make -C open-vgpu-mgr clean all test
make -C open-nvml-smi clean all test
make -C open-gridd clean all test

# Experimental / Unstable Clean-Room Components (experimental/)
make -C experimental/open-vgpu-plugin clean all test
make -C experimental/open-vgpu-guest clean all test
make -C experimental/open-nvenc clean all test diff-test hw-test diff-hw-test
make -C experimental/open-host-rm clean all test

# Repository hygiene, R580 patcher idempotency, REA evidence & script dry-run tests
python3 -m unittest discover -s tests -v
```

## Documentation
- [02 — Guest vGPU Driver Analysis & Open-Source Kernel Mediator](./docs/02-GUEST-VGPU-DRIVER-ANALYSIS-AND-OPENSOURCE.md)
- [03 — Why R620 (`620.70.06`) Dropped Pascal Kernel Support](./docs/03-GRID-620-PASCAL-SUPPORT-CHECK.md)
- [04 — 2-VM 50/50 (`GRID P4-4Q`) R580 Pure Wayland, Windows 11 (`582.99`) & Selkies Guide](./docs/04-R580-MULTI-VM-WAYLAND-WDDM-RDP.md)
- [06 — R580 Limitations, Feature Matrix & Live Verification Report](./docs/06-R580-LIMITATIONS-AND-VERIFICATION-REPORT.md)
- [07 — Reproducible Ubuntu KVM & Proxmox VE 8/9 Deployment Guide](./docs/07-UBUNTU-AND-PROXMOX-REPRODUCIBLE-DEPLOYMENT.md)
- [08 — Clean-Room Open-Source Host & Guest Daemons (`rea@6.10.1`)](./docs/08-OPEN-SOURCE-HOST-DAEMONS-REA-610.md)
- [09 — Open-Source vs. Closed-Source vGPU Software Architecture Diagrams](./docs/09-OPEN-VS-CLOSED-ARCHITECTURE-DIAGRAMS.md)
- [10 — R580 Component Classification, Remaining Blob Matrix & `@rea` Timelines](./docs/10-OPEN-SOURCE-ROADMAP-AND-EFFORT-ESTIMATE.md)
- [11 — Unified R580 Host & Guest Installation Guide](./docs/11-INSTALLATION-GUIDE-HOST-AND-GUEST.md)
- [12 — Open `vmiop` Plugin (`libopen-nvidia-vgpu.so`) & 47-Opcode Live VRPC Catalog](./docs/12-OPEN-VGPU-PLUGIN-AND-VRPC-TRACE-CATALOG.md)
- [14 — Standalone Open NVENC `13.0` (`0xd0`) / `NVC2B7` (`0xc2b7`) GP104 Protocol](./docs/14-STANDALONE-NVENC-13-GP104-PHASE0-PROTOCOL.md)
- [15 — Standalone Open NVENC `13.0` Usage, Installation & Parity Guide](./docs/15-STANDALONE-NVENC-13-GP104-USAGE.md)
- [16 — Proxmox VE vGPU Upgrade Safety & Recovery (`192.168.1.40`)](./docs/16-PROXMOX-VGPU-UPGRADE-SAFETY-AND-RECOVERY.md)
- [GP104 R580 Falcon Firmware Manifest & Extraction Guide](./firmware-blobs/gp104-vgpu-580/README.md)
- [Experimental / Unstable Components (`experimental/`)](./experimental/README.md)
- [Disclaimer, Risk Notice & AI/LLM Usage Disclosure](./DISCLAIMER.md)
