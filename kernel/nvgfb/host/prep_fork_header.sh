#!/usr/bin/env bash
# Copies NVIDIA's official nvkms-kapi.h and applies ONLY the header hunks of the fork's 620-color-range.patch to
# the copy: the layout the fork's NVKMS was built with. The official tree is never modified.
# usage: prep_fork_header.sh <ogkm-620.70.06 tree> <nullmoth fork tree> <out dir>   -> <out>/kapi/interface/nvkms-kapi.h
set -euo pipefail
T=$(cd "$1" && pwd); F=$(cd "$2" && pwd); mkdir -p "$3/kapi/interface"; O=$(cd "$3" && pwd)
P="$F/kexts/NVRM/patches/620-color-range.patch"
[ -f "$P" ] || { echo "prep_fork_header: no $P" >&2; exit 1; }
cp "$T/src/nvidia-modeset/kapi/interface/nvkms-kapi.h" "$O/kapi/interface/"
awk '/^--- /{keep = index($0, "nvkms-kapi.h") > 0} keep' "$P" > "$O/hdr.patch"
(cd "$O" && patch -s -p1 --fuzz=0 < hdr.patch)
echo "$O/kapi/interface"
