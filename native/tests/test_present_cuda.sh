#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# What NVIDIA's Smooth Motion layer (libnvidia-present.so, VK_LAYER_NV_present) uses of CUDA: the functions it imports
# from libcuda, listed in tools/tanda/testdata/70-cuda/present-cuda.txt. Host test, no GPU:
# - phase i of rt_probe (native/inproc/rt_probe_cuda_img.h) looks up and calls every function of the list;
# - where the driver's directory (NVG_DRIVER_DIR, else vendor-local/<version>) has the layer, the list is what the
#   layer imports, read from its dynamic symbol table by elf_plan.py: a driver whose layer asks for one more, or one
#   less, shows here and not on the card;
# - where it has libcuda, libcuda exports every function the phase looks up.
# Without those files the last two are not checked, and the result says so.
set -u
X=$(cd "$(dirname "$0")/../.." && pwd); T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
L=$X/tools/tanda/testdata/70-cuda/present-cuda.txt; H=$X/native/inproc/rt_probe_cuda_img.h
V=${NVG_DRIVER_VERSION:-620.85.02}; D=${NVG_DRIVER_DIR:-$X/vendor-local/$V}
die() { echo "PRESENT_CUDA FAIL: $*"; exit 1; }
[ -s "$L" ] || die "no list in $L"
[ -s "$H" ] || die "no phase in $H"
l=$(grep -v -E '^cu[A-Z][A-Za-z0-9_]*$' "$L" | head -1); [ -z "$l" ] || die "a line of the list is not a CUDA function: $l"
LC_ALL=C sort -u "$L" | cmp -s - "$L" || die "the list is not sorted, or has a name twice"
n=0
while read -r f; do
  grep -q -E "G\(f_[a-z0-9]+, $f\)" "$H" || die "phase i does not look up $f"
  grep -q -E "[^A-Za-z0-9_]$f\(" "$H" || die "phase i looks up $f and never calls it"
  n=$((n + 1))
done < "$L"
# NAMES FILE WHAT: the CUDA functions FILE imports (WHAT = imports) or defines (WHAT = exports), sorted
names() { python3 -I - "$X" "$1" "$2" <<'PYEOF'
import sys
from pathlib import Path
sys.path.insert(0, sys.argv[1])
import elf_plan
image = elf_plan.Image(Path(sys.argv[2]), 0)
want_import = sys.argv[3] == 'imports'
found = set()
for i in range(1, image.nsym):
    name, bind, kind, visibility, index = image.symbol(i)[:5]
    if name.startswith('cu') and name[2:3].isupper() and (index == 0) == want_import: found.add(name)
print('\n'.join(sorted(found)))
PYEOF
}
said=
P=$D/libnvidia-present.so.$V
if [ -f "$P" ]; then
  names "$P" imports > "$T/imports" || die "could not read the imports of $P"
  cmp -s "$T/imports" "$L" || { diff "$T/imports" "$L" | head -8; die "the list is not what ${P##*/} imports from CUDA (< the layer, > the list)"; }
  said="they are what ${P##*/} imports"
else said="no ${P##*/} to compare the list with"; fi
C=$D/libcuda.so.$V
if [ -f "$C" ]; then
  names "$C" exports > "$T/exports" || die "could not read the exports of $C"
  grep -o -E 'G\(f_[a-z0-9]+, cu[A-Za-z0-9_]+\)' "$H" | sed -E 's/.*, (cu[A-Za-z0-9_]+)\)/\1/' | LC_ALL=C sort -u > "$T/asked"
  [ -s "$T/asked" ] || die "no function looked up in $H"
  l=$(LC_ALL=C comm -23 "$T/asked" "$T/exports" | head -3 | tr '\n' ' '); [ -z "$l" ] || die "${C##*/} does not export what phase i looks up: $l"
  said="$said; ${C##*/} exports the $(grep -c '' "$T/asked") the phase looks up"
else said="$said; no ${C##*/} to look the phase's functions up in"; fi
echo "PRESENT_CUDA PASS ($n functions, all of them called by phase i; $said)"
