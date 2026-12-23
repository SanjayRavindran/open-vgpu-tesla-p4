#!/usr/bin/env python3
"""
Clean-room GP104 Falcon Firmware Manifest Extractor & Verifier for 580.196.09-vgpu-kvm.

Reads an unpacked NVIDIA-Linux-x86_64-580.196.09-vgpu-kvm nv-kernel.o_binary ELF64
object read-only, locates and decompresses the GP104 (Tesla P4) signed Falcon
firmware images and LS signatures in `.rodata` (matching exact verified SHA-256
digests), and writes or verifies `firmware-blobs/gp104-vgpu-580/BLOB_MANIFEST.json`.
No proprietary binaries are written or committed to the repository.

License: MIT
"""

from __future__ import annotations

import argparse
import hashlib
import json
import struct
import zlib
from pathlib import Path
from typing import Dict, List, Optional, Tuple

ELF64_EHDR_FMT = "<16sHHIQQQIHHHHHH"
ELF64_SHDR_FMT = "<IIQQQQIIQQ"
ELF64_RELA_FMT = "<QQq"
SHT_RELA = 4

# Expected R580 580.196.09-vgpu-kvm GP104 Falcon manifest records
R580_GP104_EXPECTED: List[Dict[str, object]] = [
    {
        "falcon_id": 8,
        "falcon_name": "ACR_HS",
        "archive_name": "acr/gp104_acr_bl",
        "container_offset": "0x294c8",
        "rodata_offset": "0x2eb50",
        "entry_id": "0x23",
        "code_size": 1280,
        "desc_size": 36,
        "is_high_secure": True,
        "code_sha256": "02df5be808af2ece6272695c1050037113c502bab60a5e51e211342c7e3ce645",
    },
    {
        "falcon_id": 1,
        "falcon_name": "PMU",
        "archive_name": "pmu/gp104_pmu_bl",
        "container_offset": "0x225f0",
        "rodata_offset": "0x36b60",
        "entry_id": "0x23",
        "code_size": 768,
        "desc_size": 24,
        "is_high_secure": False,
        "code_sha256": "f21f1cfbb8fffa8067685314367fc4c50f3f84dd99eda7c19db4292d9269b9d9",
    },
    {
        "falcon_id": 2,
        "falcon_name": "FECS",
        "archive_name": "gr/gp104_fecs_bl_code",
        "container_offset": "0x2c0f0",
        "rodata_offset": "0x2c0f0",
        "entry_id": "0x00",
        "code_size": 512,
        "desc_size": 24,
        "is_high_secure": False,
        "code_sha256": "a350776acb6d80ac30594f962aa6e02f9ae8080960773914648aeae7aadc504c",
        "desc_offset": "0x2c1f8",
        "desc_sha256": "b84cbd2a302f66b68073378c9a9989ef22b4e0e6771263c2b5478d1072b9a011",
        "ls_sig_offset": "0x2bac0",
        "ls_sig_sha256": "bdb7d23cd0d85354377eb65d7343549e83df23c71beb0b0bdcfb77082bfe9a16",
    },
    {
        "falcon_id": 3,
        "falcon_name": "GPCCS",
        "archive_name": "gr/gp104_gpccs_bl_code",
        "container_offset": "0x2d260",
        "rodata_offset": "0x2d260",
        "entry_id": "0x00",
        "code_size": 512,
        "desc_size": 24,
        "is_high_secure": False,
        "code_sha256": "7f78dd896c0efef9eac0c2db7e7f9f10682394b5a16478a306ab7188aeea9e39",
        "desc_offset": "0x2d350",
        "desc_sha256": "8dfd044c4ebd59782df05899d29447161e388adfa935e1d1bfe5b516b14d23ae",
        "ls_sig_offset": "0x2cc60",
        "ls_sig_sha256": "452d32671ff1b40e68e1600db23875b11335c55fda7808e4d77f8f70eda5d356",
    },
    {
        "falcon_id": 4,
        "falcon_name": "NVDEC0",
        "archive_name": "nvdec/gp104_nvdec_ucode",
        "container_offset": "0x2daa0",
        "rodata_offset": "0x2daa0",
        "entry_id": "0x00",
        "code_size": 110336,
        "desc_size": 236,
        "is_high_secure": False,
        "code_sha256": "cd91dce1fe5ceb5cee644a24881ff65d21a07a3ec2b5d8cff052e90a0366e736",
        "desc_offset": "0x2dbd8",
        "desc_sha256": "5fe437a371a62aed306c1b60c99d52c720129548e2e1de5bb90172b67d99746d",
    },
    {
        "falcon_id": 5,
        "falcon_name": "NVENC0",
        "archive_name": "nvenc/gp104_nvenc0_ucode",
        "container_offset": "0x29f48",
        "rodata_offset": "0x29f48",
        "entry_id": "0x00",
        "code_size": 230144,
        "desc_size": 364,
        "is_high_secure": False,
        "code_sha256": "5c95cf5cea36eaeb5670e736c3b64b69f7d63438fc49467e952f12a9b1272330",
        "desc_offset": "0x29f18",
        "desc_sha256": "74033e44dc5a6eb8f9dae15aae4a408fbbec26b220100bdadcc16f0ec5a4090d",
        "ls_sig_offset": "0x2a3e0",
        "ls_sig_sha256": "2ebe0dfe3cf9ea29b0968ace3e296679fda2ec219f98d8a38b42d34ac7605bcf",
    },
    {
        "falcon_id": 6,
        "falcon_name": "NVENC1",
        "archive_name": "nvenc/gp104_nvenc1_ucode",
        "container_offset": "0x29f60",
        "rodata_offset": "0x29f60",
        "entry_id": "0x00",
        "code_size": 230144,
        "desc_size": 364,
        "is_high_secure": False,
        "code_sha256": "5cc462cde68020a74cfee3fca143f29cb53bd66262ccbb914681b5f3f1dc70d0",
        "desc_offset": "0x29f30",
        "ls_sig_offset": "0x2a3e0",
        "ls_sig_sha256": "2ebe0dfe3cf9ea29b0968ace3e296679fda2ec219f98d8a38b42d34ac7605bcf",
    },
    {
        "falcon_id": 7,
        "falcon_name": "SEC2",
        "archive_name": "sec2/gp104_sec2_hs",
        "container_offset": "0x23438",
        "rodata_offset": "0x36698",
        "entry_id": "0x23",
        "code_size": 65792,
        "desc_size": 204,
        "is_high_secure": True,
        "code_sha256": "0208fc410b6d95d9b5bb84ec3360c350e8c5a35084eb3bc574b3275241297bc7",
        "ls_sig_offset": "0x366f8",
        "ls_sig_sha256": "cb0c8a1e03315bf1381a4b858df0eada35867fc9cd4e4ec881b703bd1c9733d2",
    },
]


def _parse_elf_rodata(elf_bytes: bytes) -> Tuple[bytes, Dict[int, int]]:
    ehdr = struct.unpack_from(ELF64_EHDR_FMT, elf_bytes, 0)
    e_shoff, e_shentsize, e_shnum, e_shstrndx = ehdr[6], ehdr[11], ehdr[12], ehdr[13]

    sections = []
    for i in range(e_shnum):
        off = e_shoff + i * e_shentsize
        sections.append(struct.unpack_from(ELF64_SHDR_FMT, elf_bytes, off))

    shstr_off = sections[e_shstrndx][4]
    shstr_sz = sections[e_shstrndx][5]
    shstr = elf_bytes[shstr_off:shstr_off + shstr_sz]

    def sec_name(idx: int) -> str:
        end = shstr.find(b"\x00", idx)
        return shstr[idx:end].decode("ascii", errors="replace")

    ro_idx: Optional[int] = None
    for idx, s in enumerate(sections):
        if sec_name(s[0]) == ".rodata":
            ro_idx = idx
            break
    if ro_idx is None:
        raise RuntimeError(".rodata section not found in ELF object")

    ro_off, ro_sz = sections[ro_idx][4], sections[ro_idx][5]
    rodata = elf_bytes[ro_off:ro_off + ro_sz]

    ro_relocs: Dict[int, int] = {}
    for s in sections:
        if s[1] == SHT_RELA and s[7] == ro_idx:
            r_off, r_sz, r_ent = s[4], s[5], s[9] or 24
            for pos in range(r_off, r_off + r_sz, r_ent):
                rel_off, _, addend = struct.unpack_from(ELF64_RELA_FMT, elf_bytes, pos)
                ro_relocs[rel_off] = addend
    return rodata, ro_relocs


def _decode_bindata_entry(rodata: bytes, ro_relocs: Dict[int, int], entry_off: int) -> Tuple[int, str, bytes]:
    uncomp_sz, comp_sz, _, flags, _ = struct.unpack_from("<IIQII", rodata, entry_off)
    data_off = ro_relocs.get(entry_off + 8)
    if data_off is None:
        raise RuntimeError(f"Missing .rela.rodata pointer at 0x{entry_off + 8:x}")
    if flags & 0x1:
        chunk = rodata[data_off:data_off + comp_sz]
        decomp = zlib.decompressobj(-15)
        payload = decomp.decompress(chunk, uncomp_sz) + decomp.flush()
    else:
        payload = rodata[data_off:data_off + uncomp_sz]
    if len(payload) != uncomp_sz:
        raise RuntimeError(f"Decompressed size mismatch at 0x{entry_off:x}: {len(payload)} != {uncomp_sz}")
    return uncomp_sz, hashlib.sha256(payload).hexdigest(), payload


def verify_binary(
    nv_kernel_o_binary: Path,
    extract_dir: Optional[Path] = None,
) -> List[Dict[str, object]]:
    elf_bytes = nv_kernel_o_binary.read_bytes()
    rodata, ro_relocs = _parse_elf_rodata(elf_bytes)

    if extract_dir is not None:
        extract_dir.mkdir(parents=True, exist_ok=True)

    verified: List[Dict[str, object]] = []
    for item in R580_GP104_EXPECTED:
        rec = dict(item)
        archive_name = str(item["archive_name"])
        off = int(str(item["rodata_offset"]), 16)
        sz, sha, payload = _decode_bindata_entry(rodata, ro_relocs, off)
        if sz != item["code_size"]:
            raise RuntimeError(f"{archive_name}: size mismatch {sz} != {item['code_size']}")
        if sha != item["code_sha256"]:
            raise RuntimeError(f"{archive_name}: sha256 mismatch {sha} != {item['code_sha256']}")

        if extract_dir is not None:
            out_bin = extract_dir / f"{archive_name}.bin"
            out_bin.parent.mkdir(parents=True, exist_ok=True)
            out_bin.write_bytes(payload)

        if "desc_offset" in item:
            doff = int(str(item["desc_offset"]), 16)
            dsz, dsha, dpayload = _decode_bindata_entry(rodata, ro_relocs, doff)
            if dsz != item["desc_size"]:
                raise RuntimeError(f"{archive_name} desc size mismatch {dsz} != {item['desc_size']}")
            if item.get("desc_sha256") and dsha != item["desc_sha256"]:
                raise RuntimeError(f"{archive_name} desc sha256 mismatch {dsha} != {item['desc_sha256']}")
            rec["desc_sha256"] = dsha
            if extract_dir is not None:
                out_desc = extract_dir / f"{archive_name}.desc.bin"
                out_desc.parent.mkdir(parents=True, exist_ok=True)
                out_desc.write_bytes(dpayload)

        if "ls_sig_offset" in item:
            loff = int(str(item["ls_sig_offset"]), 16)
            lsz, lsha, lpayload = _decode_bindata_entry(rodata, ro_relocs, loff)
            if lsz != 192 or lsha != item["ls_sig_sha256"]:
                raise RuntimeError(f"{archive_name} ls_sig mismatch: {lsha}")
            if extract_dir is not None:
                out_sig = extract_dir / f"{archive_name}.ls_sig.bin"
                out_sig.parent.mkdir(parents=True, exist_ok=True)
                out_sig.write_bytes(lpayload)

        verified.append(rec)
    return verified


def main() -> int:
    ap = argparse.ArgumentParser(description="Verify/emit R580 580.196.09 GP104 Falcon firmware manifest")
    ap.add_argument("--binary", required=True, help="Path to 580.196.09-vgpu-kvm nv-kernel.o_binary")
    ap.add_argument("--out-json", default=None, help="Optional output path for BLOB_MANIFEST.json")
    ap.add_argument(
        "--extract-dir",
        default=None,
        help="Optional output directory to extract verified Falcon .bin, .desc.bin, .ls_sig.bin payloads and BLOB_MANIFEST.json (keep git-ignored)",
    )
    args = ap.parse_args()

    extract_path = Path(args.extract_dir) if args.extract_dir else None
    records = verify_binary(Path(args.binary), extract_dir=extract_path)
    doc = {
        "driver_version": "580.196.09-vgpu-kvm",
        "architecture": "GP104 (Tesla P4, PCI 10de:1bb3, HAL_IMPL=0x1f)",
        "falcon_entries": records,
    }
    if extract_path is not None:
        manifest_out = extract_path / "BLOB_MANIFEST.json"
        manifest_out.write_text(json.dumps(doc, indent=2) + "\n", encoding="utf-8")
        print(f"Extracted {len(records)} verified R580 Falcon payloads + manifest to {extract_path}")
    if args.out_json:
        out = Path(args.out_json)
        out.parent.mkdir(parents=True, exist_ok=True)
        out.write_text(json.dumps(doc, indent=2) + "\n", encoding="utf-8")
        print(f"Wrote verified R580 Falcon manifest ({len(records)} entries) to {out}")
    elif extract_path is None:
        print(json.dumps(doc, indent=2))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
