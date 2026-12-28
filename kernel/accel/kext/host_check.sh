#!/bin/sh
# NVGA fase A2, cloud check (CI): the generated family layer is current, and the compiled vtables of the probe and of
# the kext's own classes are the family's, slot for slot. Needs clang++, c++filt and python3; no macOS SDK.
set -eu
A=$(cd "$(dirname "$0")/.." && pwd)
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
python3 "$A/tools/gen_family_headers.py" "$A/interop/iofam2-25G342.json" "$T/iofam2_25G342.h" >/dev/null
diff -u "$A/kext/gen/iofam2_25G342.h" "$T/iofam2_25G342.h" || { echo "kext/gen is stale: rerun gen_family_headers.py"; exit 1; }
# the layers the package is built from on the Mac (24H241 Sequoia, 25G450 Tahoe 26.7.5): generated from their own table,
# and that table says what 25G342 says, slot for slot
for B in 24H241 25G450; do
  python3 -I "$A/tools/gen_family_headers.py" "$A/interop/iofam2-$B.json" "$T/iofam2_$B.h" >/dev/null
  diff -u "$A/kext/gen/iofam2_$B.h" "$T/iofam2_$B.h" || { echo "kext/gen/iofam2_$B.h is stale"; exit 1; }
  python3 -I "$A/tools/compare_tables.py" "$A/interop/iofam2-25G342.json" "$A/interop/iofam2-$B.json" --strict >/dev/null \
    || { echo "$B: the table differs from 25G342"; exit 1; }
done
python3 "$A/tools/check_vtable_obj.py" "$A/interop/iofam2-25G342.json" "$A/kext/gen/iofam2_25G342.h" --keep "$T/probe"
clang++ -target x86_64-apple-macos13 -fapple-kext -mkernel -fno-rtti -fno-exceptions -std=gnu++17 -O2 \
    -DNVGA_HOST_STUBS=1 -Wall -Werror -Wno-inconsistent-missing-override -Wno-overloaded-virtual -Wno-unused-parameter \
    -I "$A/kext" -I "$A/include" -c "$A/kext/NVGAccelerator.cpp" -o "$T/NVGAccelerator.o"
clang++ -target x86_64-apple-macos13 -fapple-kext -mkernel -fno-rtti -fno-exceptions -std=gnu++17 -O2 -DNVGA_HOST_STUBS=1 -Wall -Werror -Wno-inconsistent-missing-override -Wno-overloaded-virtual -Wno-unused-parameter -I "$A/kext" -I "$A/include" -c "$A/kext/nvga_wsurf.cpp" -o "$T/nvga_wsurf.o"   # A6
for c in nvga_fam_ctx; do   # A8: on the host stubs, as NVGAccelerator.cpp
    clang++ -target x86_64-apple-macos13 -fapple-kext -mkernel -fno-rtti -fno-exceptions -std=gnu++17 -O2 -DNVGA_HOST_STUBS=1 -Wall -Werror -Wno-inconsistent-missing-override -Wno-overloaded-virtual -Wno-unused-parameter -I "$A/kext" -I "$A/include" -c "$A/kext/$c.cpp" -o "$T/$c.o"
done
clang -target x86_64-apple-macos13 -std=gnu11 -ffreestanding -fno-builtin -Wall -Wextra -Werror -I "$A/kext" -I "$A/src" -I "$A/include" -c "$A/kext/nvga_present_core.c" -o "$T/nvga_present_core.o"   # A5: kernel C, no libc
clang -target x86_64-apple-macos13 -std=gnu11 -ffreestanding -fno-builtin -Wall -Wextra -Werror -I "$A/kext" -c "$A/kext/nvga_event_core.c" -o "$T/nvga_event_core.o"   # P5: kernel C, no libc
for c in nvga_fam_pixconv nvga_fam_geom nvga_fam_rmc nvga_fam_perf_core nvga_fam_fbreg_core; do   # A8: kernel C, no libc
    clang -target x86_64-apple-macos13 -std=gnu11 -ffreestanding -fno-builtin -Wall -Wextra -Werror -I "$A/kext" -I "$A/src" -I "$A/include" -c "$A/kext/$c.c" -o "$T/$c.o"
done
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
# A7 (2508c38b:docs/historico/diseno/NVGA-A7-cabeceras-kdk.md): the tables made from the Kernel Debug Kits. 25G342's must say what the Mac's
# kernel collections say, slot for slot; the headers made from them are current; the 24G517 (macOS 15.7.4) layer
# passes the same probe; the DWARF field headers compile as C and as C++ and stay within each root's size (a
# zero-length marker may sit at the end).
python3 -I "$A/tools/compare_tables.py" "$A/interop/iofam2-25G342.json" "$A/interop/iofam2-25G342-kdk.json" --strict \
    > "$T/kc-vs-kdk.txt" || { cat "$T/kc-vs-kdk.txt"; echo "25G342: the KDK table differs from the KC table"; exit 1; }
tail -n 1 "$T/kc-vs-kdk.txt"
python3 -I "$A/tools/gen_family_headers.py" "$A/interop/iofam2-24G517.json" "$T/iofam2_24G517.h" >/dev/null
diff -u "$A/kext/gen/iofam2_24G517.h" "$T/iofam2_24G517.h" || { echo "kext/gen/iofam2_24G517.h is stale"; exit 1; }
for J in 24G517:iofam2-24G517 25G342:iofam2-25G342-kdk; do
    python3 -I "$A/tools/gen_fields_header.py" "$A/interop/${J#*:}.json" "$T/iofam2_${J%%:*}_fields.h" >/dev/null
    diff -u "$A/kext/gen/iofam2_${J%%:*}_fields.h" "$T/iofam2_${J%%:*}_fields.h" || { echo "fields header ${J%%:*} is stale"; exit 1; }
    printf '#include "gen/iofam2_%s_fields.h"\n#define S(c, d, m) enum { c##_size = d };\nNVGA_IOFAM_ROOT_SIZES(S)\n#define F(c, n, o, bo, bs, a, t) _Static_assert(o <= c##_size, #c "::" #n);\nNVGA_IOFAM_FIELD_ROWS(F)\n' \
        "${J%%:*}" > "$T/fields_${J%%:*}.c"
    clang -std=c11 -Wall -Werror -I "$A/kext" -fsyntax-only "$T/fields_${J%%:*}.c"
    clang++ -x c++ -std=c++17 -Wall -Werror -I "$A/kext" -fsyntax-only "$T/fields_${J%%:*}.c"
    # A8 H7: IOAcceleratorFamily2's members from its code (iofam_fields_asm.py, the table's family_fields): the four
    # macros nvga_fam_fbreg.cpp needs exist, and each row sits in its class's own part (after IOService, inside the
    # class's size, which must be the vtable header's sizeof), with the pipe table and the count apart
    printf '#include "gen/iofam2_%s.h"\n#include "gen/iofam2_%s_fields.h"\n#if !defined(NVGA_IOFAM_DM_FB_COUNT_OFF) || !defined(NVGA_IOFAM_DM_PIPES_OFF) || !defined(NVGA_IOFAM_DM_PIPES_N) || !defined(NVGA_IOFAM_PIPE_FB_OFF)\n#error "fbreg fields missing"\n#endif\n#define G(c, m, o, s, n, cs, t) static_assert(sizeof(c) == (cs) && (o) >= sizeof(IOService) && (o) + (s) <= sizeof(c) && (s) %% (n) == 0, #c "::" #m);\nNVGA_IOFAM_FAMILY_FIELD_ROWS(G)\nstatic_assert(NVGA_IOFAM_DM_PIPES_OFF + 8 * NVGA_IOFAM_DM_PIPES_N <= NVGA_IOFAM_DM_FB_COUNT_OFF || NVGA_IOFAM_DM_FB_COUNT_OFF + 4 <= NVGA_IOFAM_DM_PIPES_OFF, "pipe table and count overlap");\n' \
        "${J%%:*}" "${J%%:*}" > "$T/famfields_${J%%:*}.cpp"
    clang++ -std=c++17 -DNVGA_HOST_STUBS=1 -Wall -Werror -Wno-inconsistent-missing-override -Wno-overloaded-virtual \
        -I "$A/kext" -fsyntax-only "$T/famfields_${J%%:*}.cpp"
done
for B in 24G517 25G342; do
    echo "A8 H7 family fields $B: $(grep '^#define NVGA_IOFAM_\(DM\|PIPE\)_' "$A/kext/gen/iofam2_${B}_fields.h" | awk '{printf "%s=%s ", $2, $3}')"
done
python3 -I "$A/tools/check_vtable_obj.py" "$A/interop/iofam2-24G517.json" "$A/kext/gen/iofam2_24G517.h" | tail -n 1
echo "A7 KDK tables and headers: PASS"
# A8: the GL, CL and video contexts (nvga_fam_ctx.cpp), whose vtables are in their own object; and the same D-K23 check
BAD=$(python3 -c "
import importlib.util, sys
s = importlib.util.spec_from_file_location('c', sys.argv[1]); m = importlib.util.module_from_spec(s); s.loader.exec_module(m)
o = m.MachO(sys.argv[2])
print('\\n'.join(x['name'] for x in o.syms if x['type'] & 0x0f == 0x0f and not x['name'].startswith('__Z')))
" "$A/tools/check_vtable_obj.py" "$T/nvga_fam_ctx.o")
[ -z "$BAD" ] || { echo "nvga_fam_ctx.o defines non-C++ globals:"; echo "$BAD"; exit 1; }
CLASSES=$(sed -n '/#define NVGA_FAM_CTX_CLASSES/,/^$/p' "$A/kext/nvga_fam.h" | grep -o '[A-Za-z0-9]*=[A-Za-z0-9]*')
set --
for c in $CLASSES; do set -- "$@" --class "$c"; done
python3 "$A/tools/check_vtable_obj.py" "$A/interop/iofam2-25G342.json" "$A/kext/gen/iofam2_25G342.h" \
    --obj "$T/nvga_fam_ctx.o" "$@"
