# R580 Component Classification, Remaining Blob Matrix & AI-Assisted `@rea` Timelines

This document classifies every component in the **Tesla P4 (`GP104GL`) R580 (`580.196.09-vgpu-kvm` host / `580.196.07` Linux guest / `582.99` Windows 11 guest)** stack into four groups and gives empirical **AI-assisted `rea@6.10.1` (`GHIDRA_INSTALL_DIR=/opt/ghidra_12.2_PUBLIC`)** timelines for replacing the remaining unsigned proprietary binaries.

> **Stability Criterion:** A clean-room replacement is classified as **Stable** (top level) only when it is **as good as or better than** the vendor R580 binary in reliability, feature parity, and performance. Unstable / partial replacements live in [`experimental/`](../experimental/README.md).

---

## Group 1 — Signed Blobs Still Used (Hardware-Fused or OS-Signed)

1. **Hardware-Enforced Silicon Firmware (`PrivSec = 1`, immutable on GP104)**
   - Retail Tesla P4 (`GP104`) silicon has `PrivSec = 1` permanently fused (`NV_FUSE[0x21400] = 1`). The GPU BootROM (`BROM`) and High-Secure (`HS`) ACR loader verify NVIDIA RSA/AES-CMS production signatures on every Falcon image; any modification fails hardware verification (`0x4f` / `0xbadf5040`).
   - Extracted and verified from `580.196.09-vgpu-kvm` (`nv-kernel.o_binary`) in [`firmware-blobs/gp104-vgpu-580/BLOB_MANIFEST.json`](../firmware-blobs/gp104-vgpu-580/BLOB_MANIFEST.json) (**8 GP104 Falcon entries**):
     - **High-Secure (HS, BootROM-verified)**: `ACR_HS` (`acr/gp104_acr_bl`, 1,280 B) and `SEC2` (`sec2/gp104_sec2_hs`, 65,792 B + LS sig).
     - **Light-Secure (LS, WPR1 / `ACR_HS`-verified)**: `PMU` (`pmu/gp104_pmu_bl`, 768 B + RTOS), `FECS` (`gr/gp104_fecs_bl_code`, 512 B + LS sig), `GPCCS` (`gr/gp104_gpccs_bl_code`, 512 B + LS sig), `NVDEC0` (`nvdec/gp104_nvdec_ucode`, 110,336 B), `NVENC0` (`nvenc/gp104_nvenc0_ucode`, 230,144 B + LS sig), and `NVENC1` (`nvenc/gp104_nvenc1_ucode`, 230,144 B + LS sig).
     - **On-card VBIOS ROM**: Embedded Devinit / HULK signed apps.
2. **Software / OS-Verified Signed Assets**
   - **Windows 11 `582.99` WHQL driver (`nvlddmkm.sys` + WDDM UMDs)**: Signed by NVIDIA + Microsoft WHQL (`SUBSYS_11D810DE`) so OVMF UEFI Secure Boot loads it on Windows 11 24H2 without Test Signing Mode. (`nvxdapix.dll` `9,594,600` B is patched with `gridd-unlock-patcher` for FastAPI-DLS CA.)
   - **`vgpuConfig.xml` `<digest>` fields**: Checked by host RM `nv-kernel.o_binary` during `NVA081` (`0xa0810101`) profile submission; patched/normalized for `0x11D8` by [`tools/patch_r580_vgpu_config_xml.py`](../tools/patch_r580_vgpu_config_xml.py) alongside the `0xc85b7` host bypass.

---

## Group 2 — Unsigned Proprietary Binaries Retained in R580 Runtime & AI-Assisted `@rea` Timelines

Calibrated against our completed `@rea` (`rea@6.10.1` + Ghidra 12.2 + live `LD_PRELOAD`/ioctl tracing) velocity on the 5 stable host components (~15–90 mins each for simple daemons, ~2–3.5 hours for complex multi-export/VRPC libraries):

| Retained Unsigned Binary (`580.196.09` / `580.196.07`) | Where It Runs | Size / Complexity | Current `experimental/` Head Start & Exact Gap | Estimated AI-Assisted `@rea` Timeline to Stable Parity |
| :--- | :--- | :--- | :--- | :--- |
| **`libnvidia-encode.so.580.196.07`** (`libnvidia-encode.so.1`, NVENC `13.0`) | Linux Guest | `~0.24 MB` / `~0.17 MB` `.text` | [`experimental/open-nvenc/`](../experimental/open-nvenc/Makefile) beats vendor PSNR across 5/5 `diff-hw-test` cases, but lacks B-frames / lookahead / temporal AQ / async encode, and runs ~40–50% slower on HEVC 10-bit / ARGB 4:4:4 due to CPU BL16 swizzle. | **1–3 days** (`4–8` sessions) |
| **`libnvidia-vgpu.so.580.196.09`** (`vmiop` plugin) | Host Userspace | `~3.6 MB` / `~1.8 MB` `.text` (`47` VRPCs + `0x2B.0x13` static info) | [`experimental/open-vgpu-plugin/`](../experimental/open-vgpu-plugin/Makefile) implements `VER_5_0`/`VER_2_0`, `47/47` VRPCs, and R580 `0x2B.0x13` blobs (`open_vgpu_r580.c`), but relies on hybrid interposition over the vendor `.so` for full Linux + Win11 stability. | **1–2 weeks** (`12–25` sessions) |
| **Linux Guest `nv-kernel.o_binary`** (`580.196.07`) | Linux Guest Kernel | `~61 MB` multi-chip (`~0.6 MB` GP104 VRPC slice) | [`experimental/open-vgpu-guest/`](../experimental/open-vgpu-guest/Makefile) (`overlay_580/` + `patch_open_580_guest_rm.py`) has BAR0 `0x8f000` `"VRPC"` rings & loopback; needs full non-GSP Pascal HAL parity across desktop, CUDA, and NVENC. | **1–2 weeks** (`10–20` sessions) |
| **`libnvcuvid.so.580.196.07`** (`libnvcuvid.so.1`, NVDEC) | Linux Guest | `9.25 MB` / `~4.8 MB` `.text` | Not started. Bitstream parsers (`H.264`/`HEVC`/`VP9`/etc.) + `NVC1B0` (`0xc1b0`) pushbuffer submission. Vendor binary already runs at full HW speed with no API block (**low urgency**). | **1–3 weeks** (`10–20` sessions) |
| **Host `nv-kernel.o_binary`** (`580.196.09`, `0xc85b7` bypass) | Host Kernel | `~61 MB` multi-chip (`~1.5 MB` active GP104 slice) | [`experimental/open-host-rm/`](../experimental/open-host-rm/Makefile) covers WPR1/ACR LSF headers, BAR1/BAR2 bringup, and 50/50 CHID split; lacks full physical GP104 Devinit, clocks, power, thermal, PFIFO, and MMU state machines. | **3–6 weeks** (`25–50` sessions, high kernel-crash risk; combine with `experimental/kmods/nova_vgpu_mdev`) |
| **Monolithic Userspace Compilers & Runtimes** (`libcuda.so`, `libnvidia-ptxjitcompiler.so`, `libnvidia-glcore.so`, `libnvidia-glvkspirv.so`, `libEGL_nvidia.so`) | Linux Guest | **`~134 MB`** (`~70 MB` `.text`) | Hundreds of SSA optimization passes, PTX->`sm_61` SASS register allocation, GLSL/SPIR-V backends, and CUDA graph runtime. Unprivileged userspace `.so`s never block kernel upgrades. | **6–18+ months** (`200+` sessions — **skip by design**; upstream Mesa `NVK`/`NAK`/`Zink`/`Rusticl` is the open path) |
| **Windows 11 UMDs & `NVDisplay.Container`** | Windows 11 Guest | Packaged with `582.99` WHQL | Tightly coupled to Microsoft WHQL-signed `nvlddmkm.sys` and UEFI Secure Boot Code Integrity. | **Do not pursue** |

---

## Group 3 — Open-Source Components We Have in R580 (Stable — Top Level)

These components are **production-verified** on R580 (`580.196.09` host / `580.196.07` Linux / `582.99` Windows 11) and meet or beat the vendor binaries:

| Stable Component | Target Replaced | Verification / Why Stable |
| :--- | :--- | :--- |
| **`open-nvidia-vgpud`** ([`nova-vgpu/`](../nova-vgpu/Cargo.toml), Rust `GPL-2.0`) | `nvidia-vgpud` | Native R580 `0x1540` B `NVA081` structs, cold-boot `/dev/nvidiactl` creation, expands all 12 Tesla P4 profiles on `.24` & Proxmox; zero denylist. |
| **`libopen-vgxcfg.so`** ([`open-vgxcfg/`](../open-vgxcfg/Makefile), C) | `libnvidia-vgxcfg.so.580.196.09` | `0` byte diff across all `9/9` `vgxConfig*` exports and fixes NVIDIA's `vgxConfigClose` double-free bug. |
| **`open-nvidia-xid-logd`** ([`open-xid-logd/`](../open-xid-logd/Makefile), C) | `nvidia-xid-logd` | Full mock-NVML + 76-char Base64 XID dump verification and live systemd daemon operation. |
| **`open-nvidia-vgpu-mgr`** ([`open-vgpu-mgr/`](../open-vgpu-mgr/Makefile), C) | `nvidia-vgpu-mgr` | `60/60` `vmiop_*` symbols (`0` diff), native R580 structs (`0x98` B `SET_VM_NAME`, `0x1538` B `GET_VGPU_TYPE_INFO`, `0x28` B `CREATE_DEVICE`), live 50/50 2-VM boot/shutdown, `msync`-safe VRPC tap. |
| **`open-nvidia-smi` & `libopen-nvidia-ml.so`** ([`open-nvml-smi/`](../open-nvml-smi/Makefile), C) | `nvidia-smi` & `libnvidia-ml.so.580.196.09` | `109` NVML exports querying R580 `/dev/nvidiactl` (`0x2080*`, `0xa081*`) + 89-col / CSV / vGPU CLI, live-deployed in `/opt/nvidia-vgpu-580/`. |
| **`open-gridd`** ([`open-gridd/`](../open-gridd/CMakeLists.txt), C11 `MIT`) | Linux guest `/usr/bin/nvidia-gridd` (`580.196.07`) | Clean-room OpenSSL 3.x NLS/DLS daemon (RSA-2048 `.tok`, PKCE, AES-256-GCM trusted store, native R580 `NV2081` `0x20810108..0x2081010e` + `0x8` B `0x00800289`), live-verified (`Licensed`) on `580.196.07` guests (`192.168.1.14`, `192.168.1.71`). |
| **Tools, Scripts & Upstream Open Layers** | Host/Guest setup & kernel transport | `nvidia-vgpu-vfio.ko` (MIT + [`patch_r580_vfio_bar1_fault.py`](../tools/patch_r580_vfio_bar1_fault.py)), `nvidia.ko` OS shim (+ [`patch_r580_guest_nv_pci.py`](../tools/patch_r580_guest_nv_pci.py)), [`patch_r580_vgpu_config_xml.py`](../tools/patch_r580_vgpu_config_xml.py), `FastAPI-DLS`, KVM/VFIO/QEMU/OVMF/`swtpm`, R580 Wayland/GBM shims (`--strip-x11`), Docker CDI + Selkies PixelFlux. |

---

## Group 4 — Clean-Room Open-Source Replacements — Unstable / Experimental ([`experimental/`](../experimental/README.md))

Moved out of top-level production paths until they satisfy the "as good as or better than R580 vendor binary" bar:

1. [`experimental/open-nvenc/`](../experimental/open-nvenc/Makefile) — Clean-room NVENC `13.0` (`NVC2B7`) encoder (needs R580 dynamic version check, B-frames/lookahead/AQ/async encode, GPU BL16 swizzle for 10-bit/ARGB 4:4:4 throughput parity).
2. [`experimental/open-vgpu-plugin/`](../experimental/open-vgpu-plugin/Makefile) — Clean-room `vmiop` mediator plugin (currently hybrid interposer over vendor `libnvidia-vgpu.so.580.196.09`).
3. [`experimental/open-vgpu-guest/`](../experimental/open-vgpu-guest/Makefile) — Clean-room BAR0 `0x8f000` `"VRPC"` client & `open-gpu-kernel-modules` `overlay/` + `overlay_580/` research.
4. [`experimental/open-host-rm/`](../experimental/open-host-rm/Makefile) — Tier 2B GP104 physical RM HAL slice (partial slice only).
5. [`experimental/kmods/`](../experimental/kmods/) — Research `nova_vgpu_mdev.ko` & `nova_vgpu_guest.ko` kernel modules.

---

## Upstream Mesa (`NVK` + `NAK` + `Zink` + `Rusticl`) vs. Retained Guest Compilers

| Dimension | Current R580 (`580.196.07`) X11-Stripped (`vm-alma`) | Upstream Mesa (`NVK` + `NAK` + `Zink` + `Rusticl`) | Trade-off on Tesla P4 (`GP104`) vGPU |
| :--- | :--- | :--- | :--- |
| **Wayland / GBM / GTK4 (`GSK_RENDERER=ngl`)** | R580 native Wayland/GBM (`10_nvidia_wayland.json` + `15_nvidia_gbm.json`), X11 stripped | Native upstream Mesa GBM / `linux-dmabuf-v1` / `linux-drm-syncobj-v1` | **Mesa is cleaner architecturally** for pure Wayland desktop compositing |
| **OpenGL & Vulkan Compilers** | Closed `libnvidia-glcore.so` + `libnvidia-glvkspirv.so` | `NVK` + `NAK` + `Zink` + `Nouveau` (`nvc0` GL 4.5) | **Mesa provides 100% open compilers**; `NVK`/`NAK` focuses primarily on Turing (`TU102+`) |
| **CUDA `13.0` / PyTorch / `GRD` CUDA NVENC** | Full native `libcuda.so` (`13.0`) + `libnvidia-ptxjitcompiler.so` | `Rusticl` (OpenCL 3.0) only; **no CUDA** | **Current R580 stack wins decisively** |
| **10-bit 4:4:4 NVENC (`Selkies` PixelFlux)** | Native R580 `libnvidia-encode.so` (or `experimental/open-nvenc`) + `libnvcuvid.so` | **No Pascal NVENC in Mesa/Nouveau** (`PrivSec`-signed Falcon) | **Current R580 stack wins decisively** |
| **vGPU Kernel Transport** | `/dev/nvidiactl` -> BAR0 `0x8f000` `"VRPC"` -> `open-nvidia-vgpu-mgr` | `DRM_IOCTL_NOUVEAU_*` expects `nouveau.ko` physical PFIFO/MMU | **Current stack works on vGPU mdev today** |
