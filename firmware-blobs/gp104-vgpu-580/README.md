# GP104 (`Tesla P4`) R580 Falcon Firmware Manifest (`580.196.09-vgpu-kvm`)

This directory contains **metadata only** ([`BLOB_MANIFEST.json`](./BLOB_MANIFEST.json)). **Zero proprietary `.bin` firmware binaries are committed to Git.**

## Why These Blobs Are Hardware-Signed & Cannot Be Replaced
Retail NVIDIA Tesla P4 (`GP104GL`, PCI `10de:1bb3`) silicon has `PrivSec = 1` permanently fused (`NV_FUSE[0x21400] = 1`). The on-die BootROM (`BROM`) and High-Secure (`HS`) `ACR_HS` loader cryptographically verify NVIDIA production signatures on every Falcon image before execution; modifying any byte causes hardware verification failure (`0x4f` / WPR failure).

## Verified Entries in `BLOB_MANIFEST.json` (8 Falcons)

| ID | Falcon | Security Level | Archive Path (`.bin`) | Code Size (B) | Desc (B) | LS Sig (192 B) |
| :--- | :--- | :--- | :--- | ---: | ---: | :--- |
| `8` | `ACR_HS` | **HS** (BootROM) | `acr/gp104_acr_bl.bin` | `1,280` | `36` | — |
| `1` | `PMU` | LS (WPR1 / `ACR_HS`) | `pmu/gp104_pmu_bl.bin` | `768` | `24` | — |
| `2` | `FECS` | LS (WPR1 / `ACR_HS`) | `gr/gp104_fecs_bl_code.bin` | `512` | `24` | `gr/gp104_fecs_bl_code.ls_sig.bin` |
| `3` | `GPCCS` | LS (WPR1 / `ACR_HS`) | `gr/gp104_gpccs_bl_code.bin` | `512` | `24` | `gr/gp104_gpccs_bl_code.ls_sig.bin` |
| `4` | `NVDEC0` | LS (WPR1 / `ACR_HS`) | `nvdec/gp104_nvdec_ucode.bin` | `110,336` | `236` | — |
| `5` | `NVENC0` | LS (WPR1 / `ACR_HS`) | `nvenc/gp104_nvenc0_ucode.bin` | `230,144` | `364` | `nvenc/gp104_nvenc0_ucode.ls_sig.bin` |
| `6` | `NVENC1` | LS (WPR1 / `ACR_HS`) | `nvenc/gp104_nvenc1_ucode.bin` | `230,144` | `364` | `nvenc/gp104_nvenc1_ucode.ls_sig.bin` |
| `7` | `SEC2` | **HS** (BootROM) | `sec2/gp104_sec2_hs.bin` | `65,792` | `204` | `sec2/gp104_sec2_hs.ls_sig.bin` |

## How to Extract & Verify Locally (Git-Ignored `blobs/`)

Obtain the official `NVIDIA-Linux-x86_64-580.196.09-vgpu-kvm.run` installer under NVIDIA's license terms (reference SHA-256: `2d9d50815817973cb2da359f40ff2e9e54f0c21851e6698f9c37e83c1df53d20`).

### Option A — One-Shot Extractor Script (Host + Falcon + Guest + Windows)
```bash
./scripts/extract_proprietary_blobs.sh \
  --host-run /path/to/NVIDIA-Linux-x86_64-580.196.09-vgpu-kvm.run
```
This unpacks the host driver tree to `blobs/host-580/` and extracts all 8 SHA-256-verified Falcon images, descriptors, LS signatures, and a copy of `BLOB_MANIFEST.json` to `blobs/gp104-vgpu-580/`.

### Option B — Standalone Falcon Manifest Verifier / Extractor
```bash
# Verify only (prints JSON manifest to stdout, writes no binaries):
python3 tools/extract_r580_gp104_falcon_manifest.py \
  --binary blobs/host-580/kernel/nvidia/nv-kernel.o_binary

# Verify and extract .bin / .desc.bin / .ls_sig.bin into git-ignored blobs/gp104-vgpu-580/:
python3 tools/extract_r580_gp104_falcon_manifest.py \
  --binary blobs/host-580/kernel/nvidia/nv-kernel.o_binary \
  --extract-dir blobs/gp104-vgpu-580
```
