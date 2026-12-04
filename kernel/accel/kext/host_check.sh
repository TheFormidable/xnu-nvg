#!/bin/sh
# NVGA fase A2, cloud check (CI): the generated family layer is current, and the compiled vtables of the probe and of
# the kext's own classes are the family's, slot for slot. Needs clang++, c++filt and python3; no macOS SDK.
set -eu
A=$(cd "$(dirname "$0")/.." && pwd)
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
python3 "$A/tools/gen_family_headers.py" "$A/interop/iofam2-25G342.json" "$T/iofam2_25G342.h" >/dev/null
diff -u "$A/kext/gen/iofam2_25G342.h" "$T/iofam2_25G342.h" || { echo "kext/gen is stale: rerun gen_family_headers.py"; exit 1; }
python3 "$A/tools/check_vtable_obj.py" "$A/interop/iofam2-25G342.json" "$A/kext/gen/iofam2_25G342.h" --keep "$T/probe"
clang++ -target x86_64-apple-macos13 -fapple-kext -mkernel -fno-rtti -fno-exceptions -std=gnu++17 -O2 \
    -DNVGA_HOST_STUBS=1 -Wall -Werror -Wno-inconsistent-missing-override -Wno-overloaded-virtual -Wno-unused-parameter \
    -I "$A/kext" -c "$A/kext/NVGAccelerator.cpp" -o "$T/NVGAccelerator.o"
CLASSES=$(sed -n '/#define NVGA_KEXT_CLASSES/,/^$/p' "$A/kext/NVGAccelerator.h" | grep -o '[A-Za-z0-9]*=[A-Za-z0-9]*')
set --
for c in $CLASSES; do set -- "$@" --class "$c"; done
python3 "$A/tools/check_vtable_obj.py" "$A/interop/iofam2-25G342.json" "$A/kext/gen/iofam2_25G342.h" \
    --obj "$T/NVGAccelerator.o" "$@"
