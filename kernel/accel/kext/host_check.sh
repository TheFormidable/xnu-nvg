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
    -I "$A/kext" -I "$A/include" -c "$A/kext/NVGAccelerator.cpp" -o "$T/NVGAccelerator.o"
clang++ -target x86_64-apple-macos13 -fapple-kext -mkernel -fno-rtti -fno-exceptions -std=gnu++17 -O2 -DNVGA_HOST_STUBS=1 -Wall -Werror -Wno-inconsistent-missing-override -Wno-overloaded-virtual -Wno-unused-parameter -I "$A/kext" -I "$A/include" -c "$A/kext/nvga_wsurf.cpp" -o "$T/nvga_wsurf.o"   # A6
clang -target x86_64-apple-macos13 -std=gnu11 -ffreestanding -fno-builtin -Wall -Wextra -Werror -I "$A/kext" -I "$A/src" -I "$A/include" -c "$A/kext/nvga_present_core.c" -o "$T/nvga_present_core.o"   # A5: kernel C, no libc
clang -target x86_64-apple-macos13 -std=gnu11 -ffreestanding -fno-builtin -Wall -Wextra -Werror -I "$A/kext" -c "$A/kext/nvga_event_core.c" -o "$T/nvga_event_core.o"   # P5: kernel C, no libc
# D-K23: only C++ symbols may be defined (no memset/memcpy/strlen/printf... that the kernel also defines)
BAD=$(python3 -c "
import importlib.util, sys
s = importlib.util.spec_from_file_location('c', sys.argv[1]); m = importlib.util.module_from_spec(s); s.loader.exec_module(m)
o = m.MachO(sys.argv[2])
print('\\n'.join(x['name'] for x in o.syms if x['type'] & 0x0f == 0x0f and not x['name'].startswith('__Z')))
" "$A/tools/check_vtable_obj.py" "$T/NVGAccelerator.o")
[ -z "$BAD" ] || { echo "NVGAccelerator.o defines non-C++ globals:"; echo "$BAD"; exit 1; }
CLASSES=$(sed -n '/#define NVGA_KEXT_CLASSES/,/^$/p' "$A/kext/NVGAccelerator.h" | grep -o '[A-Za-z0-9]*=[A-Za-z0-9]*')
set --
for c in $CLASSES; do set -- "$@" --class "$c"; done
python3 "$A/tools/check_vtable_obj.py" "$A/interop/iofam2-25G342.json" "$A/kext/gen/iofam2_25G342.h" \
    --obj "$T/NVGAccelerator.o" "$@" | tee "$T/vtables.txt"
# P5: the family's stamp address table exists only because NVGA's init (slot 35) calls setStampBaseAddress
# (nvga_event.cpp); without the override the table stays NULL and the first signalStamp dereferences it. The slots
# P5 must own, in the compiled vtables:
for s in "NVGAEventMachine slot 35" "NVGAEventMachine slot 72" "NVGAEventMachine slot 73" "NVGAEventMachine slot 18" \
         "NVGAMemoryMap slot 18"; do
    grep -q "^$s: NVGA overrides" "$T/vtables.txt" || { echo "P5: $s is not NVGA's own"; exit 1; }
done
echo "P5 slots (event machine init 35, stamp interrupts 72/73, free; memory map free): NVGA's own"
