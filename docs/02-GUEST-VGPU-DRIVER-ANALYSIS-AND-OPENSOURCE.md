# 09 — Pascal (`GP104GL` / Tesla P4) vGPU Guest Driver Analysis & Open-Source Implementation

## 1. Executive Answers

1. **Do the Pascal vGPU guest drivers contain signed NVIDIA firmware blobs, or are they just a host–guest interface?**
   - Inside R580 guest packages (`NVIDIA-Linux-x86_64-580.196.07-grid.run`, `.deb`/`.rpm`, and Windows `582.99_grid_win10_win11_server2022_server2025_dch_64bit_international.exe`), the guest installers bundle the proprietary kernel RM (`kernel/nvidia/nv-kernel.o_binary` / `nvlddmkm.sys`) plus `gsp_*.bin` firmware for Turing+/Ampere+ bare-metal GPUs, with zero separate Pascal guest `.bin` blobs.
   - **In vGPU guest mode on Pascal (`GP104`), NONE of those Falcon or GSP firmware blobs are required or loaded.** All physical Falcons (`ACR`, `PMU`, `SEC2`, `FECS`, `GPCCS`, `NVENC`, `NVDEC`) and `PrivSec` Light-Secure authentication run strictly on the **host** physical GPU. The guest kernel driver is purely a **paravirtualized `0x8f000..0x8f05c` BAR0 + `"VRPC"` shared-ring interface** between the guest VM and the host hypervisor plugin.
2. **Does the guest package have `kernel-open`?**
   - `NVIDIA-Linux-x86_64-580.196.07-grid.run` ships `kernel-open/nvidia/` sources including `objvgpu.c` / `rpc.c` (`_issueRpcAsync`, `_issueRpcLarge`, `_issueRpcAndWait`, `rpcWriteCommonHeader`), `virt_mem_allocator_vgpu.c`, and Pascal kernel RM files, while upstream `kernel-open` targets Turing+ GSP GPUs and requires the [`experimental/open-vgpu-guest/`](../experimental/open-vgpu-guest/Makefile) BAR0 VRPC overlay (`overlay_580/` + `patch_open_580_guest_rm.py`) for non-GSP Pascal `GRID P4` support.
3. **What parts can be open source vs. proprietary?**
   - **Guest Kernel Driver (`experimental/kmods/nova_vgpu_guest/` + Rust `nova_vgpu::guest`) — 100% Open Source, Zero Signed Blobs Needed:** Full PCI probing (`10de:1bb3`), `0x8f020` virtual GPU check, `SEND_RING`/`RECV_RING`/`EVENT_RING` DMA setup, `"VRPC"` header + RPC roundtrips, MSI/INTx IRQ handling, and BAR1 `mmap()`.
   - **Userspace Scope Caveat:** While proprietary userspace libraries (`libcuda.so.580.196.07`, `libnvidia-glcore.so.580.196.07`, `libnvidia-encode.so.580.196.07`, etc.) contain no Falcon firmware blobs, they are closed-source PTX/shader/API compilers expecting `/dev/nvidiactl` + `/dev/nvidia0` RM ioctls. Full open-source guest 3D/compute would pair an open-source guest kernel driver with Mesa (`nouveau`/`nvk`/`zink`), whereas [`open-gridd/`](../open-gridd/CMakeLists.txt) handles clean-room NLS/DLS licensing against `FastAPI-DLS`.

---

## 2. Disassembly & BAR0 `"VRPC"` Ring Protocol Proof

Guest RM (`nv-kernel.o_binary`) BAR0 `"VRPC"` ring mechanics verified on GP104 vGPU:

| Guest RM Mechanism | Role in Guest RM (`nv-kernel.o_binary`) | Hardware Touchpoints Observed |
| :--- | :--- | :--- |
| `_nv013341rm` (`0x86d8e0`) | Initialize `SEND_RING` & `RECV_RING` | Zeroes two `4 KiB` DMA pages; encodes `(pfn << 12) \| 0xb` (or `0x80b`) + `pfn >> 20` into `0x8f000`/`0x8f004`/`0x8f008` and `0x8f010`/`0x8f014`/`0x8f01c` |
| `_nv044238rm` (`0x88de00`) & `rpcWriteCommonHeader` (`0x2a7da0` in `kernel-open`) | Construct 32-byte `"VRPC"` header | Writes `+0x00 = 0x03000000`, `+0x04 = 0x43505256` (`"VRPC"`), `+0x08 = 0x20 + len`, `+0x0c = func_id`, `+0x10 = 0xffffffff`, `+0x14 = 0xffffffff` |
| `_nv013262rm` (`0x86cc00`) | Enqueue `"VRPC"` request & ring doorbell | Assigns `seq`, writes staging `(pfn << 12) \| 0xb` & `pfn >> 20` into `SEND_RING[PUT]`, wraps `(PUT + 8) & 0xfff`, writes `0x8f008` (`SEND_PUT`) |
| `_nv013259rm` (`0x86cd60`) | Poll / drain `RECV_RING` reply | Polls `RECV_RING_GET`/`PUT` and advances `0x8f01c` (`RECV_GET`) |
| `_nv045460rm` (`0x86e6d0`) & `_nv037870rm` (`0xe9ad0`) | Read virtual vGPU capabilities | Reads `0x8f020` (`NV_VGPU_CONFIG`), tests bit 17 (`ecc`) and bit 20 |
| `_nv025857rm` (`0x356c0` / `0x360d5`) | Early virtual mode check | Reads `0x8f020` `[13:12]` to detect virtualized GPUs without booting bare-metal Falcons |

Verified `VRPC` `func_id` table (`NOP = 0x00` .. `GET_ENGINE_UTILIZATION = 0x3b` in proprietary `nv-kernel.o_binary` `.rodata+0x31dca96`; extended up to `0x79` in `kernel-open`):
- `0x01` `SET_GUEST_SYSTEM_INFO`, `0x02` `ALLOC_ROOT`, `0x03` `ALLOC_DEVICE`, `0x04` `ALLOC_MEMORY`, `0x06` `ALLOC_CHANNEL_DMA`, `0x0a` `FREE`, `0x16` `IDLE_CHANNELS`, `0x1a` `RM_CONTROL` / `DMA_CONTROL` (`cmd 0x2080...` / `0xc36f...` confirmed in `libnvidia-vgpu.so` `_nv007237vgpu`), `0x32` `GET_STATIC_INFO`, `0x3f` `SET_GUEST_SYSTEM_INFO_EXT`, `0x4c` `GET_STATIC_INFO2`, `0x4f` `GET_CONSOLIDATED_STATIC_INFO`.

---

## 3. Open-Source Deliverables Built & Verified

### 3.1 Clean-Room Linux `7.0` Guest Kernel Driver ([experimental/kmods/nova_vgpu_guest/](../experimental/kmods/nova_vgpu_guest/nova_vgpu_guest.c))
- GPLv2 PCI kernel module (`nova_vgpu_guest.ko`, [Makefile](../experimental/kmods/nova_vgpu_guest/Makefile), [nova_vgpu_guest.h](../experimental/kmods/nova_vgpu_guest/nova_vgpu_guest.h), [nova_vgpu_guest.c](../experimental/kmods/nova_vgpu_guest/nova_vgpu_guest.c)).
- **Safety guard**: Probes `10de:1bb3` only when `NV_VGPU_CONFIG` (`0x8f020`) bit `0` is `1` (`allow_baremetal_probe=0` default), refusing to bind onto bare-metal GPUs.
- Allocates `4 KiB` DMA-coherent `SEND_RING`, `RECV_RING`, `EVENT_RING`, and `"VRPC"` staging pages via `dmam_alloc_coherent`, programs `0x8f000..0x8f03c`, handles MSI/INTx `0x8f028` (`W1C 0x3c0`), exposes `/dev/nova-vgpu-guest%d` (`GET_INFO`, `VRPC`, `READ_REG` ioctls + BAR1 write-combine `mmap`), and **compiled cleanly with zero warnings against `Linux 7.0.0-43-generic`** on `192.168.1.15`.

### 3.2 Clean-Room Rust Guest Driver & Host<->Guest Loopback ([nova-vgpu/src/guest.rs](../nova-vgpu/src/guest.rs))
- Implements `GuestVgpuTransport`, `NovaGuestDriver` (`probe_and_init`, `call_vrpc`, `set_guest_system_info`, `get_static_info`, `shutdown`), ring PTE encoders (`encode_ring_pte_lo`, `encode_ring_pte_hi`, `decode_ring_pte`), and `HostLoopbackTransport` wiring `NovaGuestDriver` directly to `PascalVgpuInstance` (`VMMU` GFN pinning + `PascalBar0Emulator` + `VrpcEngine`).
- CLI runner [nova_vgpu_guest_tool.rs](../nova-vgpu/src/bin/nova_vgpu_guest_tool.rs) executes an end-to-end `GRID P4-2Q` Guest <-> Host `"VRPC"` bring-up (`SetGuestSystemInfo=0`, `GetStaticInfoV1=0 (fb=0x74000000)`, `AllocRoot=0`, `AllocDeviceV1=0`, `AllocChannelDma=0`) with zero Falcon or proprietary binaries.

### 3.3 Live QEMU/KVM `vfio-mdev` Hardware Verification on `192.168.1.63`
To validate the guest kernel driver inside a real virtual machine backed by Linux `vfio-mdev` on the bare-metal Tesla P4 host (`192.168.1.63`, `h61`, `Linux 7.0.0-43-generic`, `0000:01:00.0` `10de:1bb3`):
- Created the GPLv2 host `vfio-mdev` mediator module [experimental/kmods/nova_vgpu_mdev/nova_vgpu_mdev.c](../experimental/kmods/nova_vgpu_mdev/nova_vgpu_mdev.c) ([Makefile](../experimental/kmods/nova_vgpu_mdev/Makefile)) implementing Linux `7.0` `mdev_register_parent`, `vfio_register_emulated_iommu_dev`, `get_region_info_caps`, MSI/INTx `eventfd_signal`, `vmalloc_user` `16 MiB` BAR1 `mmap`, and guest DMA ring transfers via `vfio_dma_rw()`.
- Instantiated mdev `aaaaaaaa-bbbb-cccc-dddd-eeeeeeeeeeee` under `/sys/devices/platform/nova_vgpu_parent/mdev_supported_types/platform-nvidia-64/create` (`GRID P4-2Q`, IOMMU group `10`) and booted `qemu-system-x86_64` (`10.2.1`, `-enable-kvm -cpu host -m 1024M -device vfio-pci,sysfsdev=/sys/bus/mdev/devices/aaaaaaaa-bbbb-cccc-dddd-eeeeeeeeeeee`) with a `Linux 7.0.0-43-generic` + initramfs guest image running [test_guest_ioctl.c](../experimental/kmods/nova_vgpu_guest/test_guest_ioctl.c).
- **Observed Live Guest Output**:
  - Guest PCI enumeration discovered `0000:00:04.0: 0x10de:0x1bb3 sub=0x1205`.
  - `nova_vgpu_guest.ko` attached (`BOOT0=0x134000a1 FB=1856 MiB (zero Falcon blobs loaded)`) and created `/dev/nova-vgpu-guest0`.
  - `test_guest_ioctl` verified `GET_INFO` (`pmc_boot0=0x134000a1`, `vgpu_config=0x00040201`, `fb=0x74000000`, `bar1=0x1000000`), `READ_REG` (`0x000000`, `0x08f020`, `0x10f20c`, `0x500c30`), `"VRPC"` pre-init rejection (`0x56`) followed by `SET_GUEST_SYSTEM_INFO` (`0x0`), `GET_STATIC_INFO` (`0x0`, `fb=0x74000000`, `dev=0x1bb3`, `subsys=0x1205`), `ALLOC_ROOT`/`ALLOC_DEVICE`/`ALLOC_MEMORY`/`ALLOC_CHANNEL_DMA`/`RM_CONTROL` (`0x0`), `BAR1_MMAP_OK readback=0xdeadbeefcafebabe`, and `FINAL_STATS: rpc_completed=8 irq_count=8` (`GUEST_IOCTL_TEST_PASSED`).
- **Host Verification & Cleanup**: Host `dmesg` confirmed `close mdev (rpcs=8, bar1[0]=0xdeadbeefcafebabe)` on VM shutdown; mdev removal and `rmmod nova_vgpu_mdev` left the physical Tesla P4 `580.178.04` driver healthy (`nvidia-smi`: `Tesla P4`, `3MiB / 8192MiB`).
