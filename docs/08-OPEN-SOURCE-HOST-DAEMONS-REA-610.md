# Open-Source Host Daemon Replacements (`rea@6.10.1` Analysis & Verification)

This document details the clean-room open-source replacements for the closed userspace binaries in **`580.196.09-vgpu-kvm`** (`/opt/nvidia-vgpu-580/`, native R580 RM ABI), analyzed using **`rea@6.10.1`** (`GHIDRA_INSTALL_DIR=/opt/ghidra_12.2_PUBLIC`) on `192.168.1.15` and live hardware verified on the Tesla P4 KVM host `192.168.1.24` and Proxmox VE 9 (`192.168.1.40`).

---

## 1. Component Strategy: Replaced vs. Intentionally Retained

To maximize open-source transparency without destabilizing live VM GPU virtualization:

| Host Component | Status | Language / License | Role |
| :--- | :--- | :--- | :--- |
| **`open-nvidia-vgpud`** | **Replaced (Open)** | Rust / GPL-2.0 (`nova-vgpu`) | Parses `/usr/share/nvidia/vgpu/vgpuConfig.xml`, queries RM PCI IDs/mode, pushes all `NVA081` (`0xa0810101`) vGPU profile definitions and `NOTIFY_START` (`0xa0810109`) to `/dev/nvidiactl` |
| **`libopen-vgxcfg.so`** | **Replaced (Open)** | C (`open-vgxcfg`) | Self-contained XML DOM parser exporting all 9 ABI-exact `vgxConfig*` functions (`soname libnvidia-vgxcfg.so.1`) |
| **`open-nvidia-xid-logd`** | **Replaced (Open)** | C (`open-xid-logd`) | Daemonizes, locks `$RUNTIME_DIRECTORY/nvidia-xid-logd.pid`, dynamically loads `libnvidia-ml.so.1`, exits cleanly (`0`) on non-GSP GPUs (`NVML_ERROR_NOT_SUPPORTED`), or logs 76-char Base64 `nvidia-debugdump` XID reports on GSP GPUs |
| **`open-nvidia-vgpu-mgr`** | **Replaced (Open)** | C (`open-vgpu-mgr`) | Full KVM/VFIO `vmiop-env` runtime daemon: binds `/dev/nvidia-vgpuctl` & `/dev/nvidia-vgpu%d`, forks per-VM `vgpu` worker processes, manages `/dev/nvidiactl` RM client (`NV_ESC_IOCTL_XFER_CMD`, `NV01_MEMORY_LIST_SYSTEM`), and exports all `60` dynamic `vmiop_*` symbols + `vmiop_presentation` to `libnvidia-vgpu.so` |
| **`open-nvidia-smi`** & **`libopen-nvidia-ml.so`** | **Replaced (Open)** | C (`open-nvml-smi`) | Clean-room NVML (`libnvidia-ml.so.1` SONAME) & `nvidia-smi` CLI: queries `/dev/nvidiactl` & `/dev/nvidiaN` RM controls (`0x2080*` + `0xa081*`) for GP104 temperature, power, clocks, FB/BAR1 memory, active `vgpu` processes, and supported/creatable/active vGPU instances |
| **`nvidia-vgpu-vfio.ko`** | **Open (DKMS)** | C / MIT (`580.196.09`) | Packaged alongside `nvidia.ko` in `/usr/src/nvidia-vgpu-kvm-580.196.09` (`0xc85b7` `_nv060499rm` bypass in host kernel build) for automatic rebuilds across Ubuntu & Proxmox kernels |
| **`libopen-nvidia-vgpu.so`** (`experimental/open-vgpu-plugin`) | **Experimental (`Phase 1A & Phase 1B`)** | C (`experimental/open-vgpu-plugin`) | Implements `vmiop_display_vmiop_plugin@@VER_5_0` (`0xa8`B) & `vmiop_display_vmiop_env@@VER_2_0` (`0x38`B), clean-room GP104 PCI/BAR0/VMMU/CHIDMGR core (`gp104_vgpu_core.c`), host RM `NVA081`/`NVA082` bridge (`open_vgpu_rm.c`), all `47/47` live VRPC handlers (`open_vrpc_rm.c`, `open_vrpc_mmu.c`), exact `0x10758`B `0x50` & `0x7b30`B `0x9c` static-info binary layouts (`open_vgpu_static_info.c`), plus live hybrid interposition/tracing alongside `libnvidia-vgpu.so.580.196.09` |
| **Open Guest vGPU Driver (`experimental/open-vgpu-guest` + `experimental/kmods/nova_vgpu_guest.ko`)** | **Experimental (`R580 BAR0 Overlay`)** | C (`MIT / GPL-2.0`) | Clean-room guest BAR0 `0x8f000` `"VRPC"` client (`open_vgpu_guest_rpc.c`), zero-blob host↔guest R580 loopback (`test_host_guest_loopback.c`), `nova_vgpu_guest.ko`, and clean-room `580.196.07` RM overlay (`overlay_580/`, `patch_open_580_guest_rm.py`) |
| **`open-gridd`** (`/usr/bin/nvidia-gridd`) | **Replaced (Open, Live-Verified)** | C11 (`MIT`, OpenSSL 3.x) | Clean-room Linux NLS/DLS licensing daemon (`open-gridd/`): RSA-2048 `.tok` JWT verification, PKCE `/auth/v1/*` + `/leasing/v1/*`, AES-256-GCM trusted store, `/dev/nvidiactl` RM `0x20808161`/`0x20800187` status updates, `c_unit_tests`, `c_e2e_tests`, and live `systemd` + restart verification on `vm-alma` (`GRID P4-4Q` `Licensed`) against FastAPI-DLS (`https://192.168.1.24:443`) |
| **`nvidia.ko`** (`nv-kernel.o_binary`) | Retained (Stable) | Proprietary kernel core | Handles Pascal Falcon signed blobs (`ACR`, `PMU`, `SEC2`, `FECS`) and RM IOCTL dispatch |

---

## 2. `open-nvidia-vgpud` (Rust) — REA 6.10.1 Findings

Static decompilation of `nvidia-vgpud` (`0x401e20`, `0x4020a0`, `0x402ca0`, `0x4039f0`, `0x404440`, `0x40b950`, `0x40c7e0`, `0x40cea0`, `0x40dfc0`) revealed:

1. **Synchronous Oneshot Design**: `main` calls `0x402ca0` once to register profiles in kernel RM and immediately exits `0`; systemd runs `open-nvidia-vgpud` as `Type=oneshot` with `RemainAfterExit=yes`.
2. **Exact `/dev/nvidiactl` & `/dev/nvidiaN` Sequence** (implemented in [`nova-vgpu/src/rm_ioctl.rs`](../nova-vgpu/src/rm_ioctl.rs) and verified live on `580.196.09`):
   - `NV_ESC_CHECK_VERSION_STR` (`0xc04846d2`, `cmd=0`) with the running kernel version parsed from `/proc/driver/nvidia/version` (`580.196.09`), after `ensure_nvidia_char_node()` guarantees `/dev/nvidiactl` (`195:255`) and `/dev/nvidia0` (`195:0`) exist on cold boot via `/proc/devices` + `mknod` (covered by unit test `test_parse_chardev_major_and_makedev`)
   - `NV_ESC_CARD_INFO` (`0xc90046c8`, `32 * 0x48` bytes) mapping `gpu_id -> minor`
   - `NV_ESC_RM_ALLOC_V0` (`0xc020462b`, `32` bytes) allocating root `h_client`
   - `NV0000_CTRL_CMD_GPU_GET_PROBED_IDS` (`0x214`) -> `GET_PCI_INFO` (`0x21b`) -> `ATTACH_IDS` (`0x215`)
   - `open("/dev/nvidia0")` + `NV_ESC_REGISTER_FD` (`0xc00446c9`)
   - `GET_ID_INFO` (`0x202`) -> `dev_inst`, then `NV_ESC_RM_ALLOC` (`0xc030462b`, `48`-byte `NVOS64`) for `NV01_DEVICE_0` (`0x80`), `NV20_SUBDEVICE_0` (`0x2080`), using wrapping handle math `(gpu_id.wrapping_add(h_client) << 8) | suffix`
   - `NV2080_CTRL_CMD_BUS_GET_PCI_INFO` (`0x20801801`) extracting exact `[vendorId, deviceId, subsystemVendorId, subsystemId]` (`10de:1bb3:10de:11d8` on Tesla P4)
   - `NV0080_CTRL_CMD_GPU_GET_VIRTUALIZATION_MODE` (`0x800289` on `h_device`) returns **`3` (`HOST_VGPU`)** on the KVM host — matching `nvidia-vgpud`'s check skipping only guest modes `1` and `2`
   - `NVA081_VGPU_CONFIG` (`0xa081`) alloc on `h_subdev` -> `0xa0810119` (`SET_FRACTIONAL_MULTI_VGPU`) -> loop of `0xa0810101` (`4968`-byte `Nva081SetInfoParams`) -> `0xa0810109` (`NOTIFY_START`) -> `NV_ESC_RM_FREE` + `0x216` detach
3. **Full `Nva081SetInfoParams` (`0x1368` bytes) & License Token Expansion (`0x4039f0`)**:
   - Semicolon-separated XML `<license>` short tokens expand before RM submission:
     - `VPC` -> `GRID-Virtual-PC,2.0`
     - `VWS` -> `GRID-Virtual-WS,2.0`
     - `VWSExt` -> `GRID-Virtual-WS-Ext,2.0`
     - `VApps` -> `GRID-Virtual-Apps,3.0`
     - `QVDWS` -> `Quadro-Virtual-DWS,5.0`
     - `VGaming` -> `GRID-vGaming,8.0`
     - `VCS` -> `NVIDIA-vComputeServer,9.0`
   - Added missing offsets `+0x16c` (`gpuInstanceSize`), `+0x180` (`pgpu_device_id`), `+0x344` (`extraParameters`), `+0x1348` (`gpuDirectSupported`), `+0x134c` (`nvlinkP2PSupported`), `+0x1350` (`multiVgpuExclusive`), and wildcard `subsystemId == 0` pGPU lookup.

---

## 3. `libopen-vgxcfg.so` (C) — Differential Parity

Implemented in [`open-vgxcfg/open_vgxcfg.c`](../open-vgxcfg/open_vgxcfg.c) with a self-contained XML DOM parser and all 9 exports (`vgxConfigOpen`, `vgxConfigClose`, `vgxConfigReadGlobalSettings` (`0x210`), `vgxConfigWriteGlobalSettings`, `vgxConfigReadPhysGpu` (`0x18`), `vgxConfigReadPhysGpuSupportedUsm` (`0x18`), `vgxConfigReadUsmTypeByIndex` (`0xe4`), `vgxConfigReadUsmTypeById` (`0xe4`), `vgxConfigReadUsmTypeDisplay` (`0x10`)).

- Notice: Reverse-engineering `vgxConfigClose` (`0x103540`) showed NVIDIA's `.so` does not clear its global handle pointer after freeing, triggering a glibc double-free if closed twice; `libopen-vgxcfg.so` safely clears `g_active_handle = NULL` so duplicate closes return status `2` (`VGX_CFG_ERR_BAD_HANDLE`).
- Differential harness [`open-vgxcfg/test_vgxcfg_diff.c`](../open-vgxcfg/test_vgxcfg_diff.c) dynamically loads both NVIDIA's `.so` and `libopen-vgxcfg.so` side-by-side and verified **0 byte differences across all 9 exports** (size queries, small-buffer truncation status `4`, missing entries status `6`/`7`, valid reads).

---

## 4. `open-nvidia-xid-logd` (C) — Mock-NVML & Live Behavior

Implemented in [`open-xid-logd/open_xid_logd.c`](../open-xid-logd/open_xid_logd.c) matching `0x401430..0x4020f3`:
- Supports daemonized (`fork` + `setsid`, `Type=forking` systemd unit) and `--foreground` modes.
- Dynamically opens `libnvidia-ml.so.1` via `dlopen` (or `$OPEN_XID_NVML_LIB` in automated tests).
- Automated mock-NVML test suite ([`open-xid-logd/test_xid_logd.sh`](../open-xid-logd/test_xid_logd.sh)) verifies:
  1. Non-GSP GPU (`NVML_ERROR_NOT_SUPPORTED`) exits `0` cleanly and unlinks the locked PID file.
  2. GSP XID `79` delivery executes debugdump, Base64-encodes output into exact 76-character chunks bracketed by `XID dump start` / `XID dump end`, unlinks the temporary file, and shuts down cleanly on `SIGTERM`.
  3. Live on `.24` (`580.196.09`), `nvmlDeviceGetGspFirmwareMode` returns `NVML_SUCCESS`, so `nvidia-xid-logd.service` remains active listening for XID critical events on the physical GPU and exits cleanly on `SIGTERM` with PID file removal.

---

## 5. `open-nvidia-vgpu-mgr` (C) — Clean-Room `vmiop-env` Runtime Daemon

Implemented in [`open-vgpu-mgr/`](../open-vgpu-mgr/) (`nv_vgpu_vfio_abi.h`, `rm_client.h`, `rm_client.c`, `vmiop_env.h`, `vmiop_env.c`, `open_vgpu_mgr.c`, `test_vgpu_mgr_unit.c`, `Makefile`) from **`rea@6.10.1`** static analysis (`159` functions analyzed, `115` decompiled):

1. **Master Control Loop (`0x103d70`, `0x111260..0x112b90`)**:
   - Daemonizes, locks `/var/run/nvidia-vgpu-mgr/nvidia-vgpu-mgr.pid`, opens `/dev/nvidia-vgpuctl` + `/dev/nvidiactl`, verifies `NV_VFIO_VGPU_CTLDEV_VERSION_CHECK` (`0xc0107208`), allocates RM OS events `0xdae00401`/`0xdae00402` (GPU bind/unbind) and `vgpuctl` events `1..4` (`OPEN_DEVICE`, `CREATE_DEVICE`, `DELETE_DEVICE`, `GET_TYPES_INSTANCES`), and handles `NVA081` queries (`GET_PGPU_INFO` `0xa0810112`, `GET_CREATABLE_PLACEMENTS` `0xa081011c`, `UPDATE_PLACEMENT_INFO` `0xa081011e`, `GET_VGPU_TYPE_INFO` `0xa0810103`, `CREATE_LVGPU` `0xa081011f`, `DELETE_LVGPU` `0xa081011d`).
   - On `NV_VFIO_VGPU_CTL_EVENT_OPEN_DEVICE`, forks a per-VM `vgpu` worker process (`prctl(PR_SET_NAME, "vgpu")`), resets parent RM state, parses `/proc/<qemu_pid>/cmdline` (`-uuid`, `-name`), and format-packs the physical GPU PCI BDF (`%02x:%02x:%02x.%01x`, `00:01:00.0`).
2. **RM Escape Client (`0x104920..0x109c20`)**:
   - Automatically wraps ioctl payloads `> 0x100` bytes (such as `4960`-byte `GET_VGPU_TYPE_INFO` and `1168`-byte `GET_BAR_INFO`) in `NV_ESC_IOCTL_XFER_CMD` (`0xc01046d3`).
   - Maps pinned guest PFNs via `NV01_MEMORY_LIST_SYSTEM` (`0x81`, `0x80`-byte header + PFN array) and tracks both `mmap64` user VAs and kernel `mp.pLinearAddress` handles so `NV_ESC_RM_UNMAP_MEMORY` (`0x4f`) unmaps cleanly on `fdType == 1` (`/dev/nvidiactl`) and `fdType == 2` (`/dev/nvidiaN`).
3. **Full `vmiop_*` Runtime ABI (`60` Original Exports Matched)**:
   - Exports all `60` `vmiop_*` symbols (`diff -u` zero differences against NVIDIA's `nvidia-vgpu-mgr`), dynamically loads `libnvidia-vgpu.so` (`vmiop_display_vmiop_plugin@@VER_5_0` and `vmiop_display_vmiop_env@@VER_2_0`), and provides the built-in `vmiop_presentation` VNC/console plugin (`0x68` bytes, `version=0x20000`, `class=9`).
   - Unprivileged unit test suite (`make -C open-vgpu-mgr clean all test`) validates all 6 test suites (`test_abi_and_error_table`, `test_memory_buffers_and_conversion`, `test_sync_and_threads`, `test_config_plugins_and_presentation`, `test_emul_regions_pin_map_and_rm`, `test_trace_tap_and_vrpc_capture`) with `-Wall -Wextra -Werror`. Supports zero-overhead runtime `OPEN_VGPU_PLUGIN_LIB` selection and `OPEN_VGPU_TRACE_DIR` JSONL capture (using `msync(..., MS_ASYNC)` + direct `memcpy`, avoiding `/proc/self/mem` `nvidia_vma_access` faults).

---

## 6. Live R580 Verification on `192.168.1.24` (`580.196.09` Host / `580.196.07` Linux / `582.99` Windows)

- With DKMS **`nvidia-vgpu-kvm/580.196.09`** (with `0xc85b7` `_nv060499rm` bypass + `tools/patch_r580_vgpu_config_xml.py` `SUBSYS_11D8`) installed across `7.0.0-43-generic` and `7.0.0-44-generic` and all clean-room open host daemons active under `/opt/nvidia-vgpu-580/` alongside `/opt/nvidia-vgpu-580/lib/libnvidia-vgpu.so -> libnvidia-vgpu.so.580.196.09`:
  - Clean-room open host daemons run natively on the R580 RM/vGPU ABI (`0x1540` B `Nva081SetInfoParams`, `0x180` B `GET_PROBED_IDS`, `0x8` B `GET_VIRTUALIZATION_MODE`, `0x1538` B `GET_VGPU_TYPE_INFO`, `0x20c` B `GET_SUPPORTED_VGPU_TYPES`, `0x28` B `CREATE_DEVICE`, `0x98` B `SET_VM_NAME` with `vmIdType = 1U`, `0x40c` B `GET_INSTANCES`, `0x80` B `BAR_INFO_SET_DATA` with `isBar064bit`).
  - R580 guest drivers (`580.196.07` `.run`/`.rpm`/`.deb`, `582.99` `.exe`) and `open-gridd` / `gridd-unlock-patcher` are live-verified (`Licensed`) on both `vm-alma` (CUDA `13.0`, X11-stripped pure Wayland + CDI Selkies) and `vm-win11` (`582.99` WHQL, CUDA `13.0`, FreeRDP `:3389` NLA without `0x200d`).

---

## 7. Experimental Clean-Room Components ([`experimental/`](../experimental/README.md))

Moved under `experimental/` while closing remaining parity gaps against R580 vendor binaries (and cataloged in [`12-OPEN-VGPU-PLUGIN-AND-VRPC-TRACE-CATALOG.md`](./12-OPEN-VGPU-PLUGIN-AND-VRPC-TRACE-CATALOG.md)):
- **`experimental/open-vgpu-plugin/`** (`open_vgpu_plugin.h`, `gp104_vgpu_core.c`, `open_vgpu_rm.h`, `open_vgpu_rm.c`, `open_vrpc_rm.c`, `open_vrpc_mmu.c`, `open_vgpu_static_info.c`, `open_vgpu_plugin.c`, `vmiop_plugin.map`, `mock_vendor_vgpu.c`, `test_vgpu_plugin_unit.c`):
  - Exports `vmiop_display_vmiop_plugin@@VER_5_0` (`0xa8` bytes) and `vmiop_display_vmiop_env@@VER_2_0` (`0x38` bytes), verified by `make -C experimental/open-vgpu-plugin clean all test` (`5/5` suites + R580 `0x2B.0x13` static info blobs in `open_vgpu_r580.c`).
  - **Phase 1B (`open_vgpu_rm.c`, `open_vrpc_rm.c`, `open_vrpc_mmu.c`, `open_vgpu_static_info.c`)**: Adds `/dev/nvidiactl` + `NVA081`/`NVA082` host RM bridge, all `47/47` cataloged VRPC opcodes (`0x01..0x9c`), PFN pinning, BAR1/USERD MMIO forwarding, and exact `0x10758`B `0x50` / `0x7b30`B `0x9c` wire serializers.
- **Tier 2 Guest & Host RM Research (`experimental/open-vgpu-guest/`, `experimental/kmods/nova_vgpu_guest/`, `experimental/open-host-rm/`)**:
  - Implements shared MIT/GPL-2.0 guest VRPC circular ring client (`open_vgpu_guest_rpc.c`), zero-blob host↔guest R580 loopback (`test_host_guest_loopback.c`), Linux `kbuild`-verified `nova_vgpu_guest.ko`, plus the clean-room `580.196.07` `open-gpu-kernel-modules` GP104 BAR0 VRPC overlay (`overlay_580/`, `scripts/patch_open_580_guest_rm.py`) and physical host GP104 HAL slice (`libopen-host-rm-gp104.so`) implementing signed Falcon WPR1/ACR LSF headers (`8/8` Falcons matching `gp104-vgpu-580/BLOB_MANIFEST.json`) and 50/50 `GRID P4-4Q` CHID partitioning.
- **`experimental/open-nvenc/`**: Clean-room `libopen-nvidia-encode.so` (`SONAME libnvidia-encode.so.1`) exporting `10/10` ELF symbols (`NvEncodeAPIGetMaxSupportedVersion` returning `0xd0` / NVENC `13.0`), direct Pascal GP104 `NVC2B7` (`0xc2b7`) + `NVC06F` + `NVC0B5` H.264/HEVC 8-bit & 10-bit 4:2:0 / 4:4:4 (`YUV444_10BIT`) encode (`libc.so.6` only).
