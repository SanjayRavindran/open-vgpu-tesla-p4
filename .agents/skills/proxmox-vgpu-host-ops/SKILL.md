---
name: proxmox-vgpu-host-ops
description: >-
  Manage, upgrade-proof, and troubleshoot the Proxmox VE 9 (Debian 13 trixie)
  dual Tesla P4 vGPU host (192.168.1.40, PCI 0000:65:00.0 & 0000:b3:00.0),
  nvidia-vgpu-kvm/580.196.09 DKMS modules, proxmox-default-headers,
  nvidia-vgpu-dkms-ensure APT/boot guards, ldconfig libopen-nvidia-vgpu.so
  SONAME protection, pve-guests vGPU startup ordering, and vGPU VM recovery
  (1000, 1004, 1005, 7000). Use whenever inspecting, upgrading, or recovering
  the Proxmox VE vGPU host.
---

# Proxmox VE 9 Dual Tesla P4 vGPU Host Operations (`192.168.1.40`)

## Host Overview
- **OS & Kernel**: Proxmox VE 9 (`Debian GNU/Linux 13 trixie`), `intel_iommu=on iommu=pt`
- **GPUs**: Dual **NVIDIA Tesla P4 (`GP104GL`, `10de:1bb3`, `SUBSYS 10de:11d8`)** at `0000:65:00.0` and `0000:b3:00.0`
- **Host Driver & Open Daemons**: DKMS `nvidia-vgpu-kvm/580.196.09` (`nvidia.ko` + `nvidia-vgpu-vfio.ko`), `/opt/nvidia-vgpu-580/` (`nvidia-vgpud`, `nvidia-vgpu-mgr`, `nvidia-xid-logd`, `nvidia-smi`), `/usr/share/nvidia/vgpu/vgpuConfig.xml` (`12` `GRID P4-*` profiles with `subsystemId="0x11D8"`)
- **FastAPI-DLS License Server**: LXC `1002` (`fastapi-dls`, `pct exec 1002 -- systemctl is-active fastapi-dls`)
- **vGPU VMs (`mdev=nvidia-65` / `GRID P4-4Q`, `4096 MiB`)**:
  - `1000` (`ubuntu-26-selkies`): `0000:65:00.0,mdev=nvidia-65,pcie=1`, `onboot: 1` (`580.196.07` Linux guest)
  - `1005` (`ubuntu-26-jellyfin`): `0000:b3:00.0,mdev=nvidia-65,pcie=1`, `onboot: 1` (`580.196.07` Linux guest)
  - `1004` (`win11-p4`): `0000:b3:00.0,mdev=nvidia-65,pcie=1`, manual start
  - `7000` (`Eleven`): Windows 11, `onboot: 1` (can attach `0000:65:00.0,mdev=nvidia-65,pcie=1`)

## 3-Layer Upgrade-Safety Stack (Kernel Upgrades & `ldconfig`)
1. **Metapackage headers**: `proxmox-default-headers` + `patchelf` must stay installed so every `proxmox-kernel-*` upgrade pulls matching `proxmox-headers-*`.
2. **APT `DPkg::Post-Invoke` hook**: `/etc/apt/apt.conf.d/99-nvidia-vgpu-dkms` invokes `/usr/local/sbin/nvidia-vgpu-dkms-ensure.sh --apt-hook` after every `dpkg` run (closing the Proxmox `proxmox-headers-*.postinst` no-op ordering race). It builds/installs `nvidia-vgpu-kvm/580.196.09` for any kernel with `/lib/modules/<kver>/{build,modules.dep}`, patches `libopen-nvidia-vgpu.so` `DT_SONAME` to `libopen-nvidia-vgpu.so` if needed, and restores `libnvidia-vgpu.so{,.1} -> libnvidia-vgpu.so.580.196.09`.
3. **Systemd boot guard & VM ordering**:
   - `nvidia-vgpu-dkms-ensure.service` runs `/usr/local/sbin/nvidia-vgpu-dkms-ensure.sh --boot` before `nvidia-vgpud.service`, `nvidia-xid-logd.service`, and `nvidia-vgpu-mgr.service`.
   - `/etc/systemd/system/pve-guests.service.d/vgpu-order.conf` ensures `pve-guests` starts `After=nvidia-vgpud.service nvidia-vgpu-mgr.service`.

## Verification Commands
```bash
dpkg -l | grep -E "proxmox-default-headers|proxmox-headers-$(uname -r)"
dkms status
modinfo -n nvidia nvidia_vgpu_vfio
readelf -d /opt/nvidia-vgpu-580/lib/libopen-nvidia-vgpu.so | grep SONAME
readlink /opt/nvidia-vgpu-580/lib/libnvidia-vgpu.so
systemctl is-active nvidia-vgpu-dkms-ensure nvidia-vgpud nvidia-vgpu-mgr nvidia-xid-logd
nvidia-smi
nvidia-smi vgpu -s
qm list
```

## Recovery After a Kernel / `ldconfig` Failure
If `nvidia-vgpud` fails with `failed to open /dev/nvidiactl` or `qm start` fails with `could not create mediated device`:
```bash
apt-get update && apt-get install -y proxmox-default-headers "proxmox-headers-$(uname -r)" patchelf
/usr/local/sbin/nvidia-vgpu-dkms-ensure.sh --boot
systemctl reset-failed nvidia-vgpud nvidia-vgpu-mgr nvidia-xid-logd
systemctl restart nvidia-vgpud nvidia-vgpu-mgr nvidia-xid-logd
cat /sys/bus/pci/devices/0000:65:00.0/mdev_supported_types/nvidia-65/available_instances
cat /sys/bus/pci/devices/0000:b3:00.0/mdev_supported_types/nvidia-65/available_instances
qm start 1000
qm start 1005
```
