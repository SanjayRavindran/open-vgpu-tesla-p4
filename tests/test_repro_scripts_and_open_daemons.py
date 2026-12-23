import json
import os
import pathlib
import re
import shutil
import subprocess
import unittest
import xml.etree.ElementTree as ET

ROOT = pathlib.Path(__file__).resolve().parents[1]


class ReproScriptsAndOpenDaemonsTests(unittest.TestCase):
    def test_r580_evidence_and_manifest_jsons_exist_and_parse(self):
        expected = [
            ROOT / "evidence" / "nvenc-gp104-phase0" / "phase0_summary.json",
            ROOT / "firmware-blobs" / "gp104-vgpu-580" / "BLOB_MANIFEST.json",
        ]
        for p in expected:
            self.assertTrue(p.is_file(), f"Missing R580 evidence/manifest JSON: {p}")
            data = json.loads(p.read_text(encoding="utf-8"))
            self.assertIsInstance(data, dict)

    def test_open_daemon_sources_exist_without_binaries(self):
        required_files = [
            ROOT / "open-vgxcfg" / "open_vgxcfg.h",
            ROOT / "open-vgxcfg" / "open_vgxcfg.c",
            ROOT / "open-vgxcfg" / "test_vgxcfg_unit.c",
            ROOT / "open-vgxcfg" / "test_vgxcfg_diff.c",
            ROOT / "open-vgxcfg" / "Makefile",
            ROOT / "open-xid-logd" / "open_xid_logd.c",
            ROOT / "open-xid-logd" / "mock_nvml.c",
            ROOT / "open-xid-logd" / "test_xid_logd.sh",
            ROOT / "open-xid-logd" / "Makefile",
            ROOT / "open-vgpu-mgr" / "nv_vgpu_vfio_abi.h",
            ROOT / "open-vgpu-mgr" / "rm_client.h",
            ROOT / "open-vgpu-mgr" / "rm_client.c",
            ROOT / "open-vgpu-mgr" / "vmiop_env.h",
            ROOT / "open-vgpu-mgr" / "vmiop_env.c",
            ROOT / "open-vgpu-mgr" / "open_vgpu_mgr.c",
            ROOT / "open-vgpu-mgr" / "test_vgpu_mgr_unit.c",
            ROOT / "open-vgpu-mgr" / "Makefile",
            ROOT / "open-nvml-smi" / "open_nvml.h",
            ROOT / "open-nvml-smi" / "open_nvml.c",
            ROOT / "open-nvml-smi" / "open_nvidia_smi.c",
            ROOT / "open-nvml-smi" / "test_nvml_smi_unit.c",
            ROOT / "open-nvml-smi" / "Makefile",
            ROOT / "experimental" / "open-vgpu-plugin" / "open_vgpu_plugin.h",
            ROOT / "experimental" / "open-vgpu-plugin" / "open_vgpu_rm.h",
            ROOT / "experimental" / "open-vgpu-plugin" / "gp104_vgpu_core.c",
            ROOT / "experimental" / "open-vgpu-plugin" / "open_vgpu_rm.c",
            ROOT / "experimental" / "open-vgpu-plugin" / "open_vrpc_rm.c",
            ROOT / "experimental" / "open-vgpu-plugin" / "open_vrpc_mmu.c",
            ROOT / "experimental" / "open-vgpu-plugin" / "open_vgpu_static_info.c",
            ROOT / "experimental" / "open-vgpu-plugin" / "open_vgpu_plugin.c",
            ROOT / "experimental" / "open-vgpu-plugin" / "mock_vendor_vgpu.c",
            ROOT / "experimental" / "open-vgpu-plugin" / "test_vgpu_plugin_unit.c",
            ROOT / "experimental" / "open-vgpu-plugin" / "vmiop_plugin.map",
            ROOT / "experimental" / "open-vgpu-plugin" / "Makefile",
            ROOT / "experimental" / "open-vgpu-guest" / "open_vgpu_guest_rpc.h",
            ROOT / "experimental" / "open-vgpu-guest" / "open_vgpu_guest_rpc.c",
            ROOT / "experimental" / "open-vgpu-guest" / "test_host_guest_loopback.c",
            ROOT / "experimental" / "open-vgpu-guest" / "Makefile",
            ROOT / "experimental" / "open-vgpu-guest" / "overlay_580" / "open_vgpu_bar0_rpc_580.h",
            ROOT / "experimental" / "open-vgpu-guest" / "overlay_580" / "open_vgpu_bar0_rpc_580.c",
            ROOT / "experimental" / "open-vgpu-guest" / "scripts" / "patch_open_580_guest_rm.py",
            ROOT / "experimental" / "open-nvenc" / "open_nvenc.h",
            ROOT / "experimental" / "open-nvenc" / "open_nvenc.c",
            ROOT / "experimental" / "open-nvenc" / "test_nvenc_unit.c",
            ROOT / "experimental" / "open-nvenc" / "Makefile",
            ROOT / "experimental" / "open-host-rm" / "open_host_rm_gp104.h",
            ROOT / "experimental" / "open-host-rm" / "open_host_rm_gp104.c",
            ROOT / "experimental" / "open-host-rm" / "test_open_host_rm_unit.c",
            ROOT / "experimental" / "open-host-rm" / "Makefile",
            ROOT / "open-gridd" / "CMakeLists.txt",
            ROOT / "open-gridd" / "Makefile",
            ROOT / "open-gridd" / "src" / "main.c",
            ROOT / "open-gridd" / "src" / "nls_client.c",
            ROOT / "open-gridd" / "src" / "rm_client.c",
            ROOT / "open-gridd" / "src" / "token.c",
            ROOT / "open-gridd" / "src" / "trusted_store.c",
            ROOT / "open-gridd" / "tests" / "test_c_static_audit.py",
            ROOT / "docs" / "12-OPEN-VGPU-PLUGIN-AND-VRPC-TRACE-CATALOG.md",
            ROOT / "nova-vgpu" / "src" / "rm_ioctl.rs",
            ROOT / "nova-vgpu" / "src" / "bin" / "open_nvidia_vgpud.rs",
        ]
        for p in required_files:
            self.assertTrue(p.is_file(), f"Missing open daemon source: {p}")
        self.assertFalse((ROOT / "open-gridd" / "nvidia-gridd").exists(), "Proprietary binary must not be tracked")
        self.assertFalse((ROOT / "open-gridd" / "decompiled").exists(), "Decompiled vendor dumps must not be tracked")

    def test_win11_autounattend_template_valid_and_no_secrets(self):
        tmpl = ROOT / "scripts" / "templates" / "win11-autounattend.xml"
        self.assertTrue(tmpl.is_file())
        txt = tmpl.read_text(encoding="utf-8")
        self.assertIn("__ADMIN_PASSWORD__", txt)
        self.assertNotIn("sanjay", txt.lower())
        tree = ET.fromstring(txt)
        self.assertTrue(tree.tag.endswith("unattend"))

    def test_provision_win11_ps1_syntax_markers_and_no_secrets(self):
        ps1 = ROOT / "scripts" / "provision_win11_guest.ps1"
        self.assertTrue(ps1.is_file())
        txt = ps1.read_text(encoding="utf-8")
        for needle in (
            "$DlsUrl",
            "$PatchedNvxdapixPath",
            "/-/client-token",
            "FeatureType",
            "AVCHardwareEncodePreferred",
            "AVC444ModePreferred",
            "UserAuthentication",
        ):
            self.assertIn(needle, txt)
        self.assertNotIn("sanjay", txt.lower())

        for folder in ("docs", ".agents"):
            base = ROOT / folder
            if base.is_dir():
                for md in base.rglob("*.md"):
                    txt_md = md.read_text(encoding="utf-8")
                    self.assertIsNone(re.search(r"\bsanjay\b", txt_md, re.I), f"Hardcoded password leaked in {md}")

    def test_repro_shell_scripts_syntax_and_dry_run_on_posix(self):
        scripts = [
            ROOT / "scripts" / "install_open_vgpu.sh",
            ROOT / "scripts" / "install_proxmox_vgpu_host.sh",
            ROOT / "scripts" / "install_vgpu_host_dkms.sh",
            ROOT / "scripts" / "install_fastapi_dls.sh",
            ROOT / "scripts" / "setup_proxmox_vgpu_vms.sh",
            ROOT / "scripts" / "provision_linux_vgpu_guest.sh",
            ROOT / "scripts" / "provision_alma_guest.sh",
            ROOT / "open-xid-logd" / "test_xid_logd.sh",
        ]
        for s in scripts:
            self.assertTrue(s.is_file(), f"Missing script {s}")
            txt = s.read_text(encoding="utf-8")
            self.assertNotIn("sanjay", txt.lower(), f"Hardcoded password leaked in {s}")

        if os.name == "nt" or not shutil.which("bash"):
            self.skipTest("Linux bash syntax/dry-run checks run on Linux CI/.15 host")

        for s in scripts:
            r = subprocess.run(["bash", "-n", str(s)], capture_output=True, text=True)
            self.assertEqual(r.returncode, 0, f"bash -n failed for {s}: {r.stderr}")

        dry_cases = [
            ["bash", str(ROOT / "scripts" / "install_open_vgpu.sh"), "--role", "host", "--dry-run"],
            ["bash", str(ROOT / "scripts" / "install_open_vgpu.sh"), "--role", "guest-linux", "--dry-run"],
            ["bash", str(ROOT / "scripts" / "install_open_vgpu.sh"), "--role", "guest-windows", "--dry-run"],
            ["bash", str(ROOT / "scripts" / "install_vgpu_host_dkms.sh"), "--dry-run"],
            [
                "bash",
                str(ROOT / "scripts" / "install_proxmox_vgpu_host.sh"),
                "--enable-no-subscription-repo",
                "--setup-vms",
                "fresh",
                "--dry-run",
            ],
            ["bash", str(ROOT / "scripts" / "install_fastapi_dls.sh"), "--mode", "docker", "--dry-run"],
            ["bash", str(ROOT / "scripts" / "install_fastapi_dls.sh"), "--mode", "systemd", "--dry-run"],
            ["bash", str(ROOT / "scripts" / "setup_proxmox_vgpu_vms.sh"), "--mode", "fresh", "--dry-run"],
            [
                "bash",
                str(ROOT / "scripts" / "setup_proxmox_vgpu_vms.sh"),
                "--mode",
                "import-qcow2",
                "--alma-disk",
                "/tmp/a.qcow2",
                "--win11-disk",
                "/tmp/w.qcow2",
                "--dry-run",
            ],
            ["bash", str(ROOT / "scripts" / "provision_linux_vgpu_guest.sh"), "--distro", "rhel", "--dry-run", "--with-selkies"],
            ["bash", str(ROOT / "scripts" / "provision_linux_vgpu_guest.sh"), "--distro", "almalinux", "--grid-580-run", "/tmp/580.run", "--strip-x11", "--dry-run", "--with-selkies"],
            ["bash", str(ROOT / "scripts" / "provision_linux_vgpu_guest.sh"), "--distro", "rocky", "--keep-x11", "--dry-run", "--with-selkies"],
            ["bash", str(ROOT / "scripts" / "provision_linux_vgpu_guest.sh"), "--distro", "ubuntu", "--dry-run", "--with-selkies"],
            ["bash", str(ROOT / "scripts" / "provision_linux_vgpu_guest.sh"), "--distro", "debian", "--dry-run", "--with-selkies"],
            ["bash", str(ROOT / "scripts" / "provision_alma_guest.sh"), "--dry-run", "--with-selkies"],
        ]
        for cmd in dry_cases:
            r = subprocess.run(cmd, capture_output=True, text=True)
            self.assertEqual(r.returncode, 0, f"Dry-run failed ({cmd}): {r.stderr}\n{r.stdout}")

    def test_patch_open_580_guest_rm_syntax(self) -> None:
        import ast

        patcher_path = ROOT / "experimental" / "open-vgpu-guest" / "scripts" / "patch_open_580_guest_rm.py"
        txt = patcher_path.read_text(encoding="utf-8")
        ast.parse(txt, filename=str(patcher_path))
        self.assertIn("open_vgpu_bar0_rpc_580.c", txt)
        self.assertIn("HAL_IMPL_GP104", txt)


if __name__ == "__main__":
    unittest.main()
