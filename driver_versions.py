"""Pinned NVIDIA driver releases supported by XNU-NVG.

620.85.02 runfile SHA-256 is taken from NVIDIA's published .sha256sum file.
620.70.06 retains the repository's previous pin.
"""
from __future__ import annotations
import os

DEFAULT_VERSION = "620.85.02"
DRIVERS = {
    "620.70.06": {
        "runfile": "NVIDIA-Linux-x86_64-620.70.06.run",
        "url": "https://download.nvidia.com/XFree86/Linux-x86_64/620.70.06/NVIDIA-Linux-x86_64-620.70.06.run",
        "archive_sha256": "29118e3abd08c07559bcca3d9c76238d039490af0362a2e5bcfcbe7204afd4b1",
        "ogkm_tag": "620.70.06",
        "sha256_source": "existing XNU-NVG repository pin",
        # Firmware of this runfile (size, SHA-1) as the K1 RM checked it before the generated profile; lets an
        # extraction or install made before manifest.json existed be verified the same way.
        "firmware_pins": {
            "gsp_ga10x.bin": (18266264, "6af82922e1a09b7dc4a8ce4c321fbb9d2f81894b"),
            "gsp_tu10x.bin": (16692112, "e16ff38dd2f9db6958b02dea4582dc5dff9b21cc"),
            "ucodes_ga10x.bin": (56128512, "62e74fcdd2c22765993a36a796cec536eb2eed4b"),
            "ucodes_tu10x.bin": (12532480, "5ccef0d210a2cdc1f1a1becb3ff50dbad19c332b"),
        },
    },
    "620.85.02": {
        "runfile": "NVIDIA-Linux-x86_64-620.85.02.run",
        "url": "https://download.nvidia.com/XFree86/Linux-x86_64/620.85.02/NVIDIA-Linux-x86_64-620.85.02.run",
        "archive_sha256": "7e4d8a1e690ca3d4b9bd5650d19450b864ef970eb4d0a8b3a74dfcb84395e534",
        "ogkm_tag": "620.85.02",
        "ogkm_commit": "f6913565e860631c94879f463d0f3e0a7e7da9e2",
        "sha256_source": "NVIDIA official NVIDIA-Linux-x86_64-620.85.02.run.sha256sum",
    },
}
FIRMWARE_FILES = ("gsp_ga10x.bin", "ucodes_ga10x.bin", "gsp_tu10x.bin", "ucodes_tu10x.bin")
REQUIRED_FIRMWARE_FILES = ("gsp_ga10x.bin", "ucodes_ga10x.bin")

def get_driver_info(version: str | None = None) -> dict:
    selected = version or os.environ.get("NVG_DRIVER_VERSION") or DEFAULT_VERSION
    try:
        return {"version": selected, **DRIVERS[selected]}
    except KeyError as exc:
        raise ValueError(f"unsupported NVIDIA driver version {selected!r}; supported: {', '.join(sorted(DRIVERS))}") from exc

def resolve_driver_version(version: str | None = None) -> str:
    return get_driver_info(version)["version"]

if __name__ == "__main__":
    import argparse
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("--version", default=None)
    for k,v in get_driver_info(p.parse_args().version).items():
        print(f"{k}={v}")
