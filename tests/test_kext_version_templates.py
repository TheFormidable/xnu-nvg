#!/usr/bin/env python3
"""Host tests for the NVIDIA-versioned RM and NVGDisplay kext Info.plist templates."""
from __future__ import annotations

import plistlib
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
    if "@" in text:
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

    def test_templates_do_not_hardcode_old_driver_version(self) -> None:
        for relative in ("kernel/xnu/kext/Info.plist.in", "kernel/display/xnu/kext/Info.plist.in"):
            with self.subTest(template=relative):
                text = (ROOT / relative).read_text(encoding="utf-8")
                self.assertNotIn("620.70.06", text)
                self.assertIn("@NVIDIA_VERSION@", text)


if __name__ == "__main__":
    unittest.main()
