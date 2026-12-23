# Experimental & Unstable Clean-Room Components (`experimental/`)

This directory isolates clean-room components that are **not yet at production R580 (`580.196.09` / `580.196.07`) parity** with the vendor NVIDIA binaries.

> **Stability Criterion:** A replacement stays at top level only when it is **as good as or better than** the vendor R580 binary in reliability, feature coverage, and performance. Components here are kept separate for focused follow-up work and are **opt-in** in provisioning scripts (`--with-experimental`, `--with-open-nvenc`). *(Note: `open-gridd` has been promoted to top-level stable [`../open-gridd/`](../open-gridd/CMakeLists.txt) after native R580 `NV2081` live verification on `580.196.07`.)*

---

## Inventory & Gap to Production Stability

| Component | Target R580 Binary | Current State | Why Unstable / Not Ready for R580 Production | AI-Assisted `@rea` Timeline to Stable |
| :--- | :--- | :--- | :--- | :--- |
| [`open-nvenc/`](./open-nvenc/Makefile) | Linux guest `libnvidia-encode.so.580.196.07` (`13.0` / `0xd0`) | Standalone GP104 `NVC2B7` (`0xc2b7`) encoder; beats vendor PSNR across 5/5 `diff-hw-test` cases | R580 already ships native NVENC `13.0`; `open-nvenc` lacks B-frames / lookahead / temporal AQ / async encode, and has ~40–50% lower FPS on HEVC 10-bit / ARGB 4:4:4 due to CPU BL16 swizzle. | **1–3 days** (`4–8` sessions) |
| [`open-vgpu-plugin/`](./open-vgpu-plugin/Makefile) | Host `libnvidia-vgpu.so.580.196.09` (`vmiop` plugin) | `VER_5_0`/`VER_2_0` ABI, `47/47` VRPCs, R580 `0x2B.0x13` static info, hybrid interposer | Hybrid interposer delegates to `libnvidia-vgpu.so.580.196.09`; standalone path cannot yet boot/run production Linux + Windows 11 24H2 WDDM guests reliably without vendor fallback. | **1–2 weeks** (`12–25` sessions) |
| [`open-vgpu-guest/`](./open-vgpu-guest/Makefile) | Linux guest `nv-kernel.o_binary` (`580.196.07-grid`) | Clean-room BAR0 `0x8f000` `"VRPC"` client, `59`-VRPC loopback, `overlay_580/` | Research BAR0 VRPC overlay on `open-gpu-kernel-modules` (engineered for Turing+ GSP-RM); not yet parity-complete for non-GSP Pascal `GRID P4-4Q` desktop/CUDA/NVENC workloads on R580. | **1–2 weeks** (`10–20` sessions) |
| [`open-host-rm/`](./open-host-rm/Makefile) | Host `nv-kernel.o_binary` (`580.196.09-vgpu-kvm`) | Tier 2B GP104 HAL slice (WPR1/ACR LSF headers for 8 Falcons, BAR1/BAR2 bringup, 50/50 CHID split) | Partial HAL slice only; lacks full GP104 physical Devinit, clock/power/thermal, PFIFO, MMU, and scheduler state machines needed to replace host `nv-kernel.o_binary`. | **3–6 weeks** (`25–50` sessions, combined with `kmods/`) |
| [`kmods/`](./kmods/) | Host `nvidia-vgpu-vfio.ko` & guest `nvidia.ko` transport | Research Linux `7.0+` host `nova_vgpu_mdev.ko` and guest `nova_vgpu_guest.ko` (`test_guest_ioctl.c`) | Experimental mediation/transport modules; production R580 uses NVIDIA's MIT-licensed `nvidia-vgpu-vfio.ko` + DKMS `nvidia.ko`. | Included in `open-host-rm` / `open-vgpu-guest` timelines |

---

## Building & Testing Experimental Components

```bash
# Unit & ABI tests (safe on dev hosts, no live deployment)
make -C experimental/open-nvenc clean all test diff-test
make -C experimental/open-vgpu-plugin clean all test
make -C experimental/open-vgpu-guest clean all test
make -C experimental/open-host-rm clean all test

# Optional live NVENC hardware benchmark on a GPU/vGPU Linux guest
make -C experimental/open-nvenc hw-test diff-hw-test

# Linux 7.0+ kbuild check
make -C experimental/kmods/nova_vgpu_mdev KDIR=/lib/modules/$(uname -r)/build
make -C experimental/kmods/nova_vgpu_guest KDIR=/lib/modules/$(uname -r)/build
```
