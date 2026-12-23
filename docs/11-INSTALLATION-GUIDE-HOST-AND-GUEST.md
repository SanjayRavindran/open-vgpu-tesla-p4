# Complete Host & Guest Installation Guide (`open-vgpu-tesla-p4`)

This guide provides streamlined step-by-step instructions to install the **50/50 Multi-VM `open-vgpu-tesla-p4` (`580.196.09-vgpu-kvm` host + `580.196.07` Linux guest + `582.99` Windows 11 guest)** stack across **Host** and **Guest** machines.

---

## 1. Track A — `open-vgpu-tesla-p4` (`580.196.09-vgpu-kvm` 50/50 Multi-VM Host & Guests)

Use this track to partition a single Tesla P4 into **two concurrent `GRID P4-4Q` (`nvidia-65`, `4096 MiB` VRAM each) vGPUs** on **Ubuntu 24.04/26.04 KVM** or **Proxmox VE 8/9**, running our clean-room open-source host & guest components:

### Stable Production Open-Source Components (Top-Level)
1. **`open-nvidia-vgpud`** (`Rust`, `nova-vgpu/`) — R580 `NVA081` profile registrar (`0x1540` B params)
2. **`libopen-vgxcfg.so`** (`C`, `open-vgxcfg/`) — XML DOM configuration library (`9/9` exports, fixes `vgxConfigClose` double-free)
3. **`open-nvidia-xid-logd`** (`C`, `open-xid-logd/`) — NVML XID event & Base64 debugdump daemon
4. **`open-nvidia-vgpu-mgr`** (`C`, `open-vgpu-mgr/`) — KVM/VFIO `vmiop-env` runtime daemon (`60/60` `vmiop_*` exports, R580 `0x98`-byte `SET_VM_NAME` / `vmIdType = 1U`)
5. **`open-nvidia-smi` & `libopen-nvidia-ml.so`** (`C`, `open-nvml-smi/`) — Clean-room `nvidia-smi` CLI & NVML (`libnvidia-ml.so.1`)
6. **`open-gridd`** (`C11`, `open-gridd/`) — Clean-room Linux NLS/DLS licensing daemon (default `/usr/bin/nvidia-gridd`, live-verified on `580.196.07`)

### Experimental / Opt-In Open-Source Components (`experimental/`)
7. **`libopen-nvidia-vgpu.so`** (`C`, `experimental/open-vgpu-plugin/`) — Clean-room `vmiop` mediator plugin (`VER_5_0`/`VER_2_0`, `47/47` VRPCs + hybrid interposer defaulting to `/opt/nvidia-vgpu-580/lib/libnvidia-vgpu.so.580.196.09`; opt-in `--with-experimental`)
8. **`open-vgpu-guest` & `nova_vgpu_guest.ko`** (`C`, `experimental/open-vgpu-guest/`, `experimental/kmods/nova_vgpu_guest/`) — Clean-room guest BAR0 `0x8f000` `"VRPC"` client & loopback research
9. **`libopen-nvidia-encode.so`** (`C`, `experimental/open-nvenc/`) — Clean-room NVENC `13.0` (`0xd0`) userspace library (`NVC2B7` H.264/HEVC 8/10-bit 4:2:0 & 4:4:4; opt-in `--with-open-nvenc`)
10. **`libopen-host-rm-gp104.so`** (`C`, `experimental/open-host-rm/`) — Clean-room Tier 2B host GP104 physical RM HAL slice (`8/8` Category #1 signed Falcon WPR1/ACR LSF headers, 50/50 `GRID P4-4Q` split; opt-in `--with-experimental`)

### Step 0 — Extract User-Supplied Proprietary R580 Blobs (Git-Ignored `blobs/`)
No NVIDIA binaries are committed to this repository. Obtain the official R580 installers under NVIDIA's license terms and extract them locally (see [`firmware-blobs/gp104-vgpu-580/README.md`](../firmware-blobs/gp104-vgpu-580/README.md)):
```bash
./scripts/extract_proprietary_blobs.sh \
  --host-run      /path/to/NVIDIA-Linux-x86_64-580.196.09-vgpu-kvm.run \
  --guest-580-run /path/to/NVIDIA-Linux-x86_64-580.196.07-grid.run \
  --win-582-exe   /path/to/582.99_grid_win10_win11_server2022_server_2025_dch_64bit_international.exe

# Or verify/extract ONLY the 8 GP104 Falcon firmware images from nv-kernel.o_binary:
python3 tools/extract_r580_gp104_falcon_manifest.py \
  --binary blobs/host-580/kernel/nvidia/nv-kernel.o_binary \
  --extract-dir blobs/gp104-vgpu-580
```

### 1A. Hypervisor Host Installation (`--role host` on Ubuntu KVM or Proxmox VE 8/9)
```bash
# Dry-run check
bash scripts/install_open_vgpu.sh \
  --role host \
  --run-file /path/to/NVIDIA-Linux-x86_64-580.196.09-vgpu-kvm.run \
  --with-dls docker \
  --dls-url 192.168.1.24 \
  --dry-run

# Full Host Install (Ubuntu KVM with Docker FastAPI-DLS)
sudo bash scripts/install_open_vgpu.sh \
  --role host \
  --run-file /path/to/NVIDIA-Linux-x86_64-580.196.09-vgpu-kvm.run \
  --with-dls docker \
  --dls-url 192.168.1.24

# Full Host Install (Proxmox VE 8/9 one-shot host configurator: IOMMU + headers + DKMS + open daemons + systemd FastAPI-DLS + VMs)
sudo bash scripts/install_proxmox_vgpu_host.sh \
  --run-file /path/to/NVIDIA-Linux-x86_64-580.196.09-vgpu-kvm.run \
  --enable-no-subscription-repo \
  --dls-url <PROXMOX_HOST_IP> \
  --setup-vms fresh
```

This automatically applies the `0xc85b7` `_nv060499rm` RSA validation bypass, runs [`tools/patch_r580_vgpu_config_xml.py`](../tools/patch_r580_vgpu_config_xml.py) to guarantee all 12 `GRID P4-*` profiles (`0x1BB3`, `SUBSYS_11D8`), installs `/opt/nvidia-vgpu-580/`, links `libnvidia-vgpu.so -> libnvidia-vgpu.so.580.196.09`, and configures FastAPI-DLS (`:443`). Verify on the host:
```bash
dkms status
systemctl status nvidia-vgpud nvidia-vgpu-mgr nvidia-xid-logd
/opt/nvidia-vgpu-580/open-nvidia-smi
/opt/nvidia-vgpu-580/open-nvidia-smi vgpu -s
```

### 1B. Streamlined Multi-Distro Linux vGPU Guest (`580.196.07` + Pure Wayland X11 Strip + CDI)
On `192.168.1.24`, the R580 guest installers (`NVIDIA-Linux-x86_64-580.196.07-grid.run`, `.rpm`, `.deb`) and `gridd-unlock-patcher` are staged under `/home/zero/guest/`. R580 provides native Wayland/GBM (`10_nvidia_wayland.json` + `15_nvidia_gbm.json`), **CUDA `13.0`**, and **NVENC `13.0`** directly (no R620 overlay or GRD PTX downgrade required).

Run the streamlined provisioner (automatically extracts `--grid-580-run`, applies [`tools/patch_r580_guest_nv_pci.py`](../tools/patch_r580_guest_nv_pci.py) so `nvidia.ko` `-m=kernel` probes `10de:1bb3`, strips NVIDIA X11 files, builds & installs clean-room `open-gridd` as `/usr/bin/nvidia-gridd` by default, sets `GSK_RENDERER=ngl` + headless `--no-x11` `:3389` RDP, and configures Docker/Selkies in `mode = "cdi"`):
```bash
sudo bash scripts/provision_linux_vgpu_guest.sh \
  --dls-url https://192.168.1.24 \
  --grid-580-run /path/to/NVIDIA-Linux-x86_64-580.196.07-grid.run \
  --rdp-user zero \
  --rdp-pass '<YOUR_RDP_PASSWORD>' \
  --with-selkies
```
*(Pass `--gridd-patcher /path/to/gridd-unlock-patcher` to use the vendor patcher instead of `open-gridd`, `--with-open-nvenc` to opt into `experimental/open-nvenc`, or `--keep-x11` only if legacy X11/Xorg binaries such as `nvidia-settings` or `nvidia-xconfig` are explicitly desired.)*

### 1C. Windows 11 24H2 vGPU Guest Installation (`--role guest-windows`, `582.99` WHQL)
1. For unattended Windows 11 24H2 ISO installation (with WinRM NTLM and Remote Desktop pre-enabled), attach [`scripts/templates/win11-autounattend.xml`](../scripts/templates/win11-autounattend.xml) (replacing `__ADMIN_PASSWORD__`).
2. Extract & pre-patch `Display.Driver/nvxdapix.dll` (`9594600` B) on the Linux host with `7z` + `gridd-unlock-patcher`:
   ```bash
   7z x -y -o/tmp/win582 /home/zero/guest/582.99_grid_win10_win11_server2022_server_2025_dch_64bit_international.exe Display.Driver/nvxdapix.dll
   curl -sk https://192.168.1.24/-/config/root-certificate -o /tmp/dls_root_ca.pem
   cp /tmp/win582/Display.Driver/nvxdapix.dll /tmp/nvxdapix_patched.dll
   /home/zero/guest/gridd-unlock-patcher/gridd-unlock-patcher -g /tmp/nvxdapix_patched.dll -c /tmp/dls_root_ca.pem
   ```
3. Copy `582.99...exe` and `nvxdapix_patched.dll` into the Windows 11 VM and run in an elevated PowerShell prompt:
   ```powershell
   powershell -ExecutionPolicy Bypass -File scripts\provision_win11_guest.ps1 `
     -DlsUrl https://192.168.1.24 `
     -DriverInstallerPath C:\path\to\582.99_grid_win10_win11_server2022_server_2025_dch_64bit_international.exe `
     -PatchedNvxdapixPath C:\path\to\nvxdapix_patched.dll
   ```
   This binds `582.99` WHQL (`SUBSYS_11D810DE` -> `GRID P4-4Q`), replaces ONLY the `582.99` DriverStore `nvxdapix.dll`, downloads the FastAPI-DLS token (`FeatureType=1`), disables `Microsoft Basic Display Adapter`, removes RDP `0x200d` policy overrides, and enables NLA (`UserAuthentication=1`).
