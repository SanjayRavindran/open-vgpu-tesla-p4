# 16 — Proxmox VE vGPU Upgrade Safety & Recovery (`192.168.1.40`)

This document captures the root-cause analysis (RCA) of the December 2026 Proxmox VE 9 (`192.168.1.40`) kernel-upgrade vGPU outage and the 3-layer defense-in-depth hardening deployed on the host and in [`scripts/install_proxmox_vgpu_host.sh`](../scripts/install_proxmox_vgpu_host.sh) / [`scripts/install_vgpu_host_dkms.sh`](../scripts/install_vgpu_host_dkms.sh) so kernel upgrades and `ldconfig` runs cannot break vGPU again.

---

## 1. Incident Root-Cause Analysis (Dec 5–7, 2026 on `192.168.1.40`)

After an `apt upgrade` updated `proxmox-kernel-7.0` from `7.0.14-26-pve` to `7.0.14-32-pve` and the host rebooted on Dec 7, 2026, all vGPU daemons failed (`nvidia-vgpud`: `failed to open /dev/nvidiactl: No such device or address`, `nvidia-vgpu-mgr` dependency failure, `nvidia-xid-logd`: `Driver Not Loaded`) and auto-started vGPU VMs (`1000`, `1005`, `7000`) failed with `could not create mediated device`.

Three independent root causes contributed:

1. **Missing `proxmox-default-headers` metapackage**:
   Only the version-pinned `proxmox-headers-7.0.14-26-pve` package was installed. Neither `proxmox-headers-7.0` nor `proxmox-default-headers` was installed, so upgrading `proxmox-kernel-7.0` to `7.0.14-32-pve-signed` did not pull `proxmox-headers-7.0.14-32-pve`, preventing DKMS from building `nvidia-vgpu-kvm/580.196.09`.
2. **Proxmox `proxmox-headers-*.postinst` is a no-op**:
   Even when matching headers are installed alongside a new kernel, `/var/lib/dpkg/info/proxmox-headers-*-pve.postinst` does **not** invoke `/etc/kernel/header_postinst.d/dkms`. Only `proxmox-kernel-*-pve-signed.postinst` runs `/etc/kernel/postinst.d/dkms`. Because `dpkg` has no ordering dependency between `proxmox-kernel-*` and `proxmox-headers-*`, `proxmox-kernel-*` can be configured before `proxmox-headers-*` is unpacked/configured, causing `dkms_autoinstaller` to skip the build without retrying later.
3. **`ldconfig` SONAME collision on `libnvidia-vgpu.so`**:
   Both `/opt/nvidia-vgpu-580/lib/libnvidia-vgpu.so.580.196.09` and the Nov 25 build of `/opt/nvidia-vgpu-580/lib/libopen-nvidia-vgpu.so` carried `DT_SONAME = libnvidia-vgpu.so`. When `apt upgrade` ran `ldconfig` (scanning `/etc/ld.so.conf.d/nvidia-vgpu-580.conf`), `ldconfig` rewrote `/opt/nvidia-vgpu-580/lib/libnvidia-vgpu.so` to point to `libopen-nvidia-vgpu.so` instead of `libnvidia-vgpu.so.580.196.09`.

---

## 2. Three-Layer Defense-in-Depth Architecture

| Layer | Mechanism | What It Prevents |
| :--- | :--- | :--- |
| **1. Package Graph** | `proxmox-default-headers` + `patchelf` | Ensures every `apt upgrade` that bumps `proxmox-kernel-*` automatically pulls the matching `proxmox-headers-*` package. |
| **2. APT `DPkg::Post-Invoke` Hook** | `/etc/apt/apt.conf.d/99-nvidia-vgpu-dkms` -> `/usr/local/sbin/nvidia-vgpu-dkms-ensure.sh --apt-hook` | Runs **after** all `dpkg` unpack/configure steps finish (closing the `proxmox-headers-*.postinst` no-op race): verifies `nvidia` + `nvidia_vgpu_vfio` exist for every `/lib/modules/*` with `build/` + `modules.dep` (running `dkms autoinstall` / `dkms install --force` + `depmod -a` if missing), patches `libopen-nvidia-vgpu.so` `DT_SONAME` to `libopen-nvidia-vgpu.so` if needed, and restores `libnvidia-vgpu.so{,.1} -> libnvidia-vgpu.so.580.196.09`. |
| **3. Systemd Boot Guard & Ordering** | `nvidia-vgpu-dkms-ensure.service` (`--boot`) + drop-ins on `nvidia-vgpud.service`, `nvidia-xid-logd.service`, and `pve-guests.service.d/vgpu-order.conf` | Safety net before `nvidia-vgpud`/`nvidia-xid-logd`/`nvidia-vgpu-mgr` start: verifies/rebuilds DKMS for `uname -r`, checks the `libnvidia-vgpu.so` symlink, loads `nvidia` + `nvidia_vgpu_vfio`, and keeps `pve-guests` waiting until `nvidia-vgpud` and `nvidia-vgpu-mgr` are up. |

---

## 3. Host Inventory (`192.168.1.40` — Proxmox VE 9 / Debian 13 `trixie`)

- **Physical GPUs**: Dual **NVIDIA Tesla P4 (`GP104GL`, `10de:1bb3`, `SUBSYS 10de:11d8`)** at `0000:65:00.0` and `0000:b3:00.0`.
- **Host Driver & Open Daemons**: DKMS `nvidia-vgpu-kvm/580.196.09` (`nvidia.ko` + `nvidia-vgpu-vfio.ko`), `/opt/nvidia-vgpu-580/` (`nvidia-vgpud`, `nvidia-vgpu-mgr`, `nvidia-xid-logd`, `nvidia-smi`), `/usr/share/nvidia/vgpu/vgpuConfig.xml` (`12` `GRID P4-*` profiles with `subsystemId="0x11D8"`).
- **Licensing Container**: LXC `1002` (`fastapi-dls`, `systemd` `fastapi-dls.service`).
- **vGPU VMs (`mdev=nvidia-65` / `GRID P4-4Q`, `4096 MiB`)**:
  - `1000` (`ubuntu-26-selkies`): `0000:65:00.0,mdev=nvidia-65,pcie=1` (`onboot: 1`, `580.196.07` Linux guest)
  - `1005` (`ubuntu-26-jellyfin`): `0000:b3:00.0,mdev=nvidia-65,pcie=1` (`onboot: 1`, `580.196.07` Linux guest)
  - `1004` (`win11-p4`): `0000:b3:00.0,mdev=nvidia-65,pcie=1` (manual start)
  - `7000` (`Eleven`): Windows 11 (`onboot: 1`; optional `0000:65:00.0,mdev=nvidia-65,pcie=1`)

---

## 4. Verification & Emergency Recovery Checklist

Verify health before or after any `apt upgrade` / reboot:

```bash
dpkg -l | grep -E "proxmox-default-headers|proxmox-headers-$(uname -r)"
dkms status
modinfo -n nvidia nvidia_vgpu_vfio
readelf -d /opt/nvidia-vgpu-580/lib/libopen-nvidia-vgpu.so | grep SONAME
readlink /opt/nvidia-vgpu-580/lib/libnvidia-vgpu.so
systemctl is-active nvidia-vgpu-dkms-ensure nvidia-vgpud nvidia-vgpu-mgr nvidia-xid-logd
nvidia-smi
nvidia-smi vgpu -s | grep -E "GPU |GRID P4-4Q"
```

If an unexpected kernel or daemon issue ever occurs:

```bash
apt-get update && apt-get install -y proxmox-default-headers "proxmox-headers-$(uname -r)" patchelf
/usr/local/sbin/nvidia-vgpu-dkms-ensure.sh --boot
systemctl reset-failed nvidia-vgpud nvidia-vgpu-mgr nvidia-xid-logd
systemctl restart nvidia-vgpud nvidia-vgpu-mgr nvidia-xid-logd
qm start 1000 && qm start 1005
```
