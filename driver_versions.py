"""Pinned NVIDIA driver releases supported by XNU-NVG.

620.85.02 runfile SHA-256 is mirrored from the Nixpkgs nvidia-x11 source pin
(SRI fk2KHmkMo9S5vVZQ0ZRQuGTvlw600Kizp038uEOV5TQ=), not claimed as an
NVIDIA-published checksum. 620.70.06 retains the repository's previous pin.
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
    },
    "620.85.02": {
        "runfile": "NVIDIA-Linux-x86_64-620.85.02.run",
        "url": "https://download.nvidia.com/XFree86/Linux-x86_64/620.85.02/NVIDIA-Linux-x86_64-620.85.02.run",
        "archive_sha256": "7e4d8a1e690ca3d4b9bd5650d19450b864ef970eb4d3a0b3a78dfcb84395e534",
        "ogkm_tag": "620.85.02",
        "sha256_source": "Nixpkgs nvidia-x11 source pin (SRI fk2KHmkMo9S5vVZQ0ZRQuGTvlw600Kizp038uEOV5TQ=)",
    },
}
FIRMWARE_FILES = ("gsp_ga10x.bin", "ucodes_ga10x.bin", "gsp_tu10x.bin", "ucodes_tu10x.bin")
REQUIRED_FIRMWARE_FILES = ("gsp_ga10x.bin", "ucodes_ga10x.bin")

def get_driver_info(version: str | None = None) -> dict[str, str]:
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
