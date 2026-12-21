#!/usr/bin/env python3
"""Host tests for the NVIDIA-versioned RM and NVGDisplay kext Info.plist templates."""
from __future__ import annotations

import plistlib
import re
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
RM_ID = "com.theformidable.xnu-nvg.NVGRM"
DISPLAY_ID = "com.theformidable.xnu-nvg.NVGDisplay"
VERSIONS = ("620.70.06", "620.85.02")


def render(path: Path, replacements: dict[str, str]) -> dict:
    text = path.read_text(encoding="utf-8")
    for key, value in replacements.items():
        text = text.replace(f"@{key}@", value)
    if re.search(r"@[A-Z_]+@", text):
        raise AssertionError(f"unexpanded template token in {path}")
    return plistlib.loads(text.encode("utf-8"))


class KextVersionTemplateTests(unittest.TestCase):
    def test_rm_bundle_metadata_tracks_selected_nvidia_version(self) -> None:
        template = ROOT / "kernel/xnu/kext/Info.plist.in"
        for version in VERSIONS:
            with self.subTest(version=version):
                info = render(template, {"BUNDLE_ID": RM_ID, "NVIDIA_VERSION": version})
                self.assertEqual(info["CFBundleIdentifier"], RM_ID)
                self.assertEqual(info["CFBundleShortVersionString"], version)
                self.assertEqual(info["CFBundleVersion"], version)
                self.assertEqual(info["OSBundleCompatibleVersion"], version)

    def test_display_bundle_and_rm_dependency_track_same_version(self) -> None:
        template = ROOT / "kernel/display/xnu/kext/Info.plist.in"
        for version in VERSIONS:
            with self.subTest(version=version):
                info = render(template, {
                    "DISPLAY_BUNDLE_ID": DISPLAY_ID,
                    "NVGRM_BUNDLE_ID": RM_ID,
                    "NVIDIA_VERSION": version,
                    "KPI_VERSION": "8.0.0",
                })
                self.assertEqual(info["CFBundleIdentifier"], DISPLAY_ID)
                self.assertEqual(info["CFBundleShortVersionString"], version)
                self.assertEqual(info["CFBundleVersion"], version)
                self.assertEqual(info["OSBundleCompatibleVersion"], version)
                self.assertEqual(info["OSBundleLibraries"][RM_ID], version)
                self.assertEqual(info["OSBundleLibraries"]["com.apple.kpi.iokit"], "8.0.0")

    def test_nvgfb_and_nvga_control_record_selected_driver_version(self) -> None:
        fb = render(ROOT / "kernel/nvgfb/kext/Info.plist.in", {
            "BUNDLE_ID": "com.theformidable.xnu-nvg.NVGFramebuffer", "VERSION": "0.1.13",
            "NVIDIA_DRIVER_VERSION": "620.85.02", "PROVIDER": "NVGDisplayDevice", "PROBE": "1000",
            "EXTRA_LIBS": "", "EXTRA_PERSONALITIES": "",
        })
        self.assertEqual(fb["CFBundleVersion"], "0.1.13")
        self.assertEqual(fb["NVGNvidiaDriverVersion"], "620.85.02")
        ctl = render(ROOT / "kernel/accel/control/Info.plist.in", {
            "BUNDLE_ID": "com.theformidable.xnu-nvg.NVGAControl", "VERSION": "0.3.0",
            "NVIDIA_VERSION": "620.85.02",
        })
        self.assertEqual(ctl["CFBundleVersion"], "0.3.0")
        self.assertEqual(ctl["NVGNvidiaDriverVersion"], "620.85.02")

    def test_nvgdisplay_reports_the_selected_ogkm_kapi_release(self) -> None:
        display = (ROOT / "kernel/display/xnu/src/nvgd_os.c").read_text(encoding="utf-8")
        glue = (ROOT / "kernel/display/xnu/include/nvgd_glue.h").read_text(encoding="utf-8")
        host_test = (ROOT / "kernel/display/xnu/host/test_nvgd.c").read_text(encoding="utf-8")
        self.assertIn("return NV_VERSION_STRING;", display)
        self.assertIn("NV_VERSION_STRING", glue)
        self.assertIn("strcmp(nvgd_kapi_version(), NV_VERSION_STRING)", host_test)
        self.assertNotIn('nvgd_kapi_version(), "620.70.06"', host_test)

    def test_inproc_loader_binds_manifest_and_vendor_dir_to_its_build_release(self) -> None:
        loader = (ROOT / "native/inproc/nvg_loader.c").read_text(encoding="utf-8")
        build = (ROOT / "native/build_inproc.sh").read_text(encoding="utf-8")
        self.assertIn("NVG_DEFAULT_DRIVER_VERSION", loader)
        self.assertIn("nvg-closure-%s.manifest", loader)
        self.assertIn("vendor-local/%s", loader)
        self.assertIn("NVG_DRIVER_VERSION", loader)
        self.assertIn("NVG_DEFAULT_DRIVER_VERSION=", build)
        self.assertNotIn("nvg-closure-620.70.06.manifest", loader)
        self.assertNotIn("vendor-local/620.70.06", loader)
    def test_nvga_clients_share_the_host_tested_rm_version_parser(self) -> None:
        parser = (ROOT / "kernel/accel/include/nvga_version.h").read_text(encoding="utf-8")
        control = (ROOT / "kernel/accel/control/NVGAControl.cpp").read_text(encoding="utf-8")
        surf = (ROOT / "kernel/accel/kext/nvga_surf.cpp").read_text(encoding="utf-8")
        runner = (ROOT / "kernel/accel/host/run_host.sh").read_text(encoding="utf-8")
        self.assertIn("nvga_parse_version_triplet", parser)
        self.assertIn("nvga_parse_version_triplet(owner->ptrs.version, c.rm_version)", control)
        self.assertIn("nvga_parse_version_triplet(s->ptrs.version, c.rm_version)", surf)
        self.assertIn("test_nvga_version.c", runner)

    def test_nvga_surface_caps_report_runtime_rm_version(self) -> None:
        source = (ROOT / "kernel/accel/kext/nvga_surf.cpp").read_text(encoding="utf-8")
        self.assertIn("nvga_parse_version_triplet(s->ptrs.version, c.rm_version)", source)
        self.assertNotIn("c.rm_version[0] = 620", source)

    def test_nvga_rm_backend_version_is_selected_at_build_time(self) -> None:
        backend = (ROOT / "kernel/accel/rm/nvga_rm.c").read_text(encoding="utf-8")
        host_test = (ROOT / "kernel/accel/rm/host/test_nvga_rm.c").read_text(encoding="utf-8")
        runner = (ROOT / "kernel/accel/rm/host/run_rm_host.sh").read_text(encoding="utf-8")
        control = (ROOT / "kernel/accel/control/NVGAControl.cpp").read_text(encoding="utf-8")
        self.assertIn("#ifndef NVGA_RM_VERSION", backend)
        self.assertIn("!str_eq(ptrs->version, NVGA_RM_VERSION)", backend)
        self.assertIn(".version = NVGA_RM_VERSION", host_test)
        self.assertIn('version.mk', runner)
        self.assertIn('strcmp(ptrs.version, NVGA_RM_VERSION)', control)
        self.assertNotIn("620.70.06", backend + host_test + control)

    def test_nvga_accelerator_refuses_runtime_rm_version_mismatch(self) -> None:
        gate = (ROOT / "kernel/accel/kext/nvga_gate.cpp").read_text(encoding="utf-8")
        build = (ROOT / "kernel/accel/kext/build_kext.sh").read_text(encoding="utf-8")
        self.assertIn("NVGA_EXPECTED_RM_VERSION", gate)
        self.assertIn("strcmp(ptrs.version, NVGA_EXPECTED_RM_VERSION)", gate)
        self.assertIn("NVGA_EXPECTED_RM_VERSION", build)
        self.assertIn("-DNVGA_EXPECTED_RM_VERSION=", build)

    def test_nvgfb_kapi_version_comes_from_selected_ogkm_release(self) -> None:
        header = (ROOT / "kernel/nvgfb/include/nvgfb_core.h").read_text(encoding="utf-8")
        builder = (ROOT / "kernel/nvgfb/build_kext.sh").read_text(encoding="utf-8")
        host = (ROOT / "kernel/nvgfb/host/run_host_tests.sh").read_text(encoding="utf-8")
        self.assertIn("#ifndef NVGFB_KAPI_VERSION", header)
        self.assertNotIn('NVGFB_KAPI_VERSION   "620.70.06"', header)
        self.assertIn("NVGFB_KAPI_VERSION=", builder)
        self.assertIn("NVERSION", builder)
        self.assertIn("version.mk", host)
        self.assertIn("NVGFB_KAPI_VERSION", host)

    def test_templates_do_not_hardcode_old_driver_version(self) -> None:
        for relative in ("kernel/xnu/kext/Info.plist.in", "kernel/display/xnu/kext/Info.plist.in"):
            with self.subTest(template=relative):
                text = (ROOT / relative).read_text(encoding="utf-8")
                self.assertNotIn("620.70.06", text)
                self.assertIn("@NVIDIA_VERSION@", text)


if __name__ == "__main__":
    unittest.main()
