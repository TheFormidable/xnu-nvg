#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# NVGAccelerator.kext (fase A3m, 2508c38b:docs/historico/diseno/NVGA-A3m-metal.md) on the Mac: build and check, without installing or loading.
#
#   kernel/accel/kext/build_kext.sh OGKM_TREE OUT_DIR
#
# OGKM_TREE: NVIDIA's open-gpu-kernel-modules at selected supported tag, unmodified (on the Mac: vendor-local/ogkm620);
# only its headers are used, by rm/nvga_rm.c. Log in OUT_DIR/build.log, summary in OUT_DIR/nvga-a3m-build.txt:
#   1. rm/nvga_rm.c (NVGA's RM client, validated on the card through NVGAControl in the 11th K1 boot), src/nvga_core.c
#      (planes, grants, holds; host-tested), NVGAccelerator.cpp (the family slots), nvga_gate.cpp (probe, start, Metal
#      arming) and nvga_surf.cpp (A4: NVGA's user client, IOSurface planes); kmod_info as Xcode writes it for a C++ kext;
#   2. one executable (libkmod, libkmodc++, libcc_kext), Info.plist, ad-hoc signature, SHA256SUMS;
#   3. checks: kmod_info; no __cxa_atexit; every undefined symbol resolved by the libraries OSBundleLibraries names
#      (kmutil libraries); kmutil print-diagnostics; no global the kernel also defines (D-K23); no x87/SSE instruction;
#      largest stack frames; the two vtable checks against the SDK (check_vtable_obj.py: the family probe and the
#      kext's own object).
# The kext can only load from the auxiliary KC (IOAcceleratorFamily2 is in the System KC). Installing it in
# /Library/Extensions and rebuilding the auxKC needs root, and Isaac's go-ahead: this script never does it.
set -uo pipefail
PATH=/usr/bin:/bin:/usr/sbin:/sbin
[ "$(uname -s)" = Darwin ] || { echo "build_kext.sh: macOS only (the cloud check is host_check.sh)"; exit 2; }
T=$(cd "${1:?OGKM_TREE}" && pwd) || exit 2
mkdir -p "${2:?OUT_DIR}" && O=$(cd "$2" && pwd) || exit 2
X=$(cd "$(dirname "$0")" && pwd); A=$(cd "$X/.." && pwd)
ID=com.theformidable.xnu-nvg.NVGAccelerator; VER=0.6.53
LOG=$O/build.log; SUM=$O/nvga-a3m-build.txt
: > "$LOG"; : > "$SUM"
say() { echo "$*" | tee -a "$SUM"; }
die() { say "STOP: $*"; say "NVGA A3m BUILD FAIL"; exit 1; }
VER=$(sed -n 's/^NVIDIA_VERSION *= *//p' "$T/version.mk")
case "$VER" in 620.70.06|620.85.02) ;; *) die "$T has unsupported NVIDIA version $VER";; esac
SDK=$(xcrun --show-sdk-path); KH="$SDK/System/Library/Frameworks/Kernel.framework/Headers"
NV=(-I "$T/src/common/sdk/nvidia/inc" -I "$T/src/common/inc" -I "$T/kernel-open/common/inc"
    -I "$T/src/nvidia/arch/nvalloc/unix/include" -I "$T/src/common/shared/inc" -I "$T/src/nvidia/interface")
INC=(-I "$X" -I "$A/rm" -I "$A/src" -I "$A/include" -I "$A/../gpusel/include")
KCC=(xcrun clang -arch x86_64 -mmacosx-version-min=13.0 -mkernel -DKERNEL -isystem "$KH" -Wall -Werror
     "-DNVGA_RM_VERSION=\"$VER\"" -Wno-unused-parameter -O2)
CXX=(xcrun clang++ -arch x86_64 -mmacosx-version-min=13.0 -mkernel -DKERNEL -isystem "$KH" -std=gnu++17
     -fno-rtti -fno-exceptions -fapple-kext -O2 -Wall -Werror -Wno-inconsistent-missing-override
     -Wno-overloaded-virtual -Wno-unused-parameter -Wno-unused-command-line-argument "${INC[@]}")
# The family layer's build: NVGA_IOFAM, else this Mac's build when the repository has its table, else 25G342.
IOFAM=$(printenv NVGA_IOFAM 2>/dev/null || true)
if [ -z "$IOFAM" ]; then
  IOFAM=$(sw_vers -buildVersion 2>/dev/null || true)
  [ -n "$IOFAM" ] && [ -s "$A/interop/iofam2-$IOFAM.json" ] || IOFAM=25G342
fi
for f in "$A/interop/iofam2-$IOFAM.json" "$X/gen/iofam2_$IOFAM.h" "$X/gen/iofam2_${IOFAM}_fields.h"; do
  [ -s "$f" ] || die "family layer $IOFAM: missing $f"
done
# The witnesses of the raw offsets (tools/gen_witness.py), where the table's build had its collections to take them from.
# Witnesses are facts about offsets, so another build's serve a table that says the same slot for slot (24H241's with
# 25G450's): the binary built for one then proves itself on the other.
for w in "$X/gen/witness_$IOFAM.h" "$X"/gen/witness_*.h; do
  [ -s "$w" ] || continue
  B=${w##*/witness_}; B=${B%.h}
  if [ "$B" = "$IOFAM" ] || python3 -I "$A/tools/compare_tables.py" "$A/interop/iofam2-$IOFAM.json" "$A/interop/iofam2-$B.json" --strict >/dev/null; then
    CXX+=("-DNVGA_WITNESS_HEADER=\"gen/witness_$B.h\""); break
  fi
done
CXX+=("-DNVGA_IOFAM_HEADER=\"gen/iofam2_$IOFAM.h\"" "-DNVGA_IOFAM_FIELDS_HEADER=\"gen/iofam2_${IOFAM}_fields.h\"" "-DNVGA_EXPECTED_RM_VERSION=\"$VER\"")
say "family layer: $IOFAM"
rm -rf "$O/obj"; mkdir -p "$O/obj"

# 1 -------------------------------------------------------------------------------------------------------------------
. "$X/../../../tools/pjobs.sh"
cc1() { local what=$1; shift; "$@" >> "$LOG" 2>&1 || { echo "FAIL $what" >> "$LOG"; return 1; }; }
par cc1 "nvga_rm.c" "${KCC[@]}" -std=gnu11 "${INC[@]}" "${NV[@]}" -c "$A/rm/nvga_rm.c" -o "$O/obj/nvga_rm.o"
par cc1 "nvga_ce.c" "${KCC[@]}" -std=gnu11 "${INC[@]}" "${NV[@]}" -c "$A/rm/nvga_ce.c" -o "$O/obj/nvga_ce.o"
par cc1 "nvga_vamap.c" "${KCC[@]}" -std=gnu11 "${INC[@]}" "${NV[@]}" -c "$A/rm/nvga_vamap.c" -o "$O/obj/nvga_vamap.o"
par cc1 "nvga_fam_perf_rm.c" "${KCC[@]}" -std=gnu11 "${INC[@]}" "${NV[@]}" -c "$A/rm/nvga_fam_perf_rm.c" -o "$O/obj/nvga_fam_perf_rm.o"   # A8: spec 09 §2
par cc1 "nvga_core.c" "${KCC[@]}" -std=gnu11 "${INC[@]}" -c "$A/src/nvga_core.c" -o "$O/obj/nvga_core.o"
par cc1 "nvga_event_core.c" "${KCC[@]}" -std=gnu11 "${INC[@]}" -c "$X/nvga_event_core.c" -o "$O/obj/nvga_event_core.o"
par cc1 "NVGAccelerator.cpp" "${CXX[@]}" -c "$X/NVGAccelerator.cpp" -o "$O/obj/NVGAccelerator.o"
par cc1 "nvga_gate.cpp" "${CXX[@]}" -c "$X/nvga_gate.cpp" -o "$O/obj/nvga_gate.o"
par cc1 "nvgsel_core.c" "${KCC[@]}" -std=gnu11 "${INC[@]}" -c "$A/../gpusel/src/nvgsel_core.c" -o "$O/obj/nvgsel_core.o"   # GPU selection policy
par cc1 "nvga_gpusel.cpp" "${CXX[@]}" -c "$X/nvga_gpusel.cpp" -o "$O/obj/nvga_gpusel.o"
par cc1 "nvga_surf.cpp" "${CXX[@]}" -c "$X/nvga_surf.cpp" -o "$O/obj/nvga_surf.o"
par cc1 "nvga_wsurf.cpp" "${CXX[@]}" -c "$X/nvga_wsurf.cpp" -o "$O/obj/nvga_wsurf.o"
par cc1 "nvga_layout.cpp" "${CXX[@]}" -c "$X/nvga_layout.cpp" -o "$O/obj/nvga_layout.o"
par cc1 "nvga_cache.cpp" "${CXX[@]}" -c "$X/nvga_cache.cpp" -o "$O/obj/nvga_cache.o"
par cc1 "nvga_present_core.c" "${KCC[@]}" -std=gnu11 "${INC[@]}" -c "$X/nvga_present_core.c" -o "$O/obj/nvga_present_core.o"
par cc1 "nvga_present.cpp" "${CXX[@]}" "${NV[@]}" -c "$X/nvga_present.cpp" -o "$O/obj/nvga_present.o"
par cc1 "nvga_present_pipe.cpp" "${CXX[@]}" "${NV[@]}" -c "$X/nvga_present_pipe.cpp" -o "$O/obj/nvga_present_pipe.o"
par cc1 "nvga_event.cpp" "${CXX[@]}" -c "$X/nvga_event.cpp" -o "$O/obj/nvga_event.o"
# A8 (2508c38b:docs/historico/diseno/NVGA-A8-sala-limpia.md): the clean-room pieces, pure C cores and their kext layers
for c in nvga_fam_pixconv nvga_fam_geom nvga_fam_rmc nvga_fam_perf_core nvga_fam_fbreg_core nvga_gamma_core; do
  par cc1 "$c.c" "${KCC[@]}" -std=gnu11 "${INC[@]}" -c "$X/$c.c" -o "$O/obj/$c.o"
done
for c in nvga_fam_ctx nvga_fam_rmc_kext nvga_fam_perf nvga_fam_fbreg nvga_agdc nvga_gamma_fb; do
  par cc1 "$c.cpp" "${CXX[@]}" -c "$X/$c.cpp" -o "$O/obj/$c.o"
done
par_wait || die "$(grep '^FAIL ' "$LOG" | tr '\n' ' ')(build.log)"
cat > "$O/kmod_info.c" <<EOC
/* Generated by kernel/accel/kext/build_kext.sh: what Xcode writes for a C++ IOKit kext (no routines of its own:
 * libkmodc++'s _start/_stop run the C++ constructors and register the classes). */
#include <mach/mach_types.h>
#include <mach/kmod.h>
extern kern_return_t _start(kmod_info_t *, void *);
extern kern_return_t _stop(kmod_info_t *, void *);
__attribute__((visibility("default"))) KMOD_EXPLICIT_DECL($ID, "$VER", _start, _stop)
__private_extern__ kmod_start_func_t *_realmain = 0;
__private_extern__ kmod_stop_func_t *_antimain = 0;
__private_extern__ int _kext_apple_cc = __APPLE_CC__;
EOC
"${KCC[@]}" -c "$O/kmod_info.c" -o "$O/obj/kmod_info.o" >> "$LOG" 2>&1 || die "kmod_info.c"
say "objects: $(ls "$O/obj" | tr '\n' ' ')"

# 2 -------------------------------------------------------------------------------------------------------------------
B=$O/NVGAccelerator.kext; rm -rf "$B"; mkdir -p "$B/Contents/MacOS"
E=$B/Contents/MacOS/NVGAccelerator
xcrun clang++ -arch x86_64 -mmacosx-version-min=13.0 -nostdlib -Xlinker -kext "$O"/obj/*.o -lkmodc++ -lkmod -lcc_kext \
  -o "$E" >> "$LOG" 2>&1 || die "kext link failed (build.log)"
sed -e "s/@BUNDLE_ID@/$ID/g" -e "s/@VERSION@/$VER/g" "$X/Info.plist.in" > "$B/Contents/Info.plist"
plutil -lint "$B/Contents/Info.plist" >> "$LOG" 2>&1 || die "Info.plist does not parse"
codesign --force --sign - "$B" >> "$LOG" 2>&1 || say "warning: ad-hoc signature failed"
say "executable: $(stat -f %z "$E") bytes"

# 3 -------------------------------------------------------------------------------------------------------------------
fail=0
xcrun nm -m "$E" > "$O/nm-m.txt"; xcrun nm -gU "$E" > "$O/nm-gU.txt"; xcrun nm -u "$E" | sort > "$O/undefined.txt"
grep -q ' external _kmod_info$' "$O/nm-m.txt" && say "check kmod_info: present" || { say "check kmod_info: MISSING"; fail=1; }
if grep -q -E '^___cxa_atexit$|^___dso_handle$' "$O/undefined.txt"; then say "check __cxa_atexit: REFERENCED"; fail=1
else say "check __cxa_atexit: not referenced"; fi
if python3 -I "$A/tools/check_data_addends.py" "$E" > "$O/addends.txt" 2>&1; then say "check data addends: $(tail -1 "$O/addends.txt")"
else say "check data addends: FAIL (addends.txt): $(head -3 "$O/addends.txt" | tr '\n' ' ')"; fail=1; fi
if kmutil libraries -p "$B" -a x86_64 --undef-symbols > "$O/libraries.txt" 2>&1; then
  say "check libraries (kmutil): $(wc -l < "$O/undefined.txt" | tr -d ' ') undefined, all resolved (libraries.txt)"
else
  say "check libraries (kmutil): unresolved symbols (libraries.txt): $(grep -m5 '_' "$O/libraries.txt" | tr '\n' ' ')"; fail=1
fi
# kmutil libraries also resolves symbols only com.apple.kpi.private exports, which kmutil then refuses to link into
# the auxiliary collection (thread_call_cancel_wait, 13th K1 preparation): every undefined symbol must be a public KPI
# (xnu's exports, interop/xnu-12377.1.9-kpi-x86_64.txt) or a class of the families in OSBundleLibraries.
if python3 -I "$A/tools/check_kpi.py" "$A/interop/xnu-12377.1.9-kpi-x86_64.txt" "$A/interop/iofam2-$IOFAM.json" \
     "$O/undefined.txt" > "$O/kpi.txt" 2>&1; then say "check public KPI only: $(tail -1 "$O/kpi.txt")"
else say "check public KPI only: FAIL (kpi.txt): $(grep -m5 'NOT A KPI' "$O/kpi.txt" | tr '\n' ' ')"; fail=1; fi
kmutil print-diagnostics -p "$B" -a x86_64 > "$O/diagnostics.txt" 2>&1; rc=$?
say "check kmutil print-diagnostics: rc $rc (diagnostics.txt, no staging, no load)"
[ "$rc" = 0 ] || fail=1
# D-K23: defined globals may only be C++ symbols, kmod glue, the nvga_ C API of rm/nvga_rm.c and nvgsel_ (kernel/gpusel)
awk '{print $3}' "$O/nm-gU.txt" | grep -v -E '^__Z|^_kmod_info$|^_nvga_|^_nvgsel_' > "$O/other-globals.txt" || true
CRT="_memset _memcpy _memmove _memcmp _bzero _bcopy _bcmp _strlen _strcmp _strncmp _snprintf _printf _IOLog _panic"
col=0; for s in $CRT; do grep -qx "$s" <(awk '{print $3}' "$O/nm-gU.txt") && col=$((col + 1)); done
say "check globals: $(wc -l < "$O/other-globals.txt" | tr -d ' ') outside C++/kmod/nvga_ (other-globals.txt), $col C runtime collisions"
[ -s "$O/other-globals.txt" ] && fail=1; [ "$col" = 0 ] || fail=1
xcrun otool -tvV "$E" > "$O/disasm.txt" 2>/dev/null
fpu=$(grep -E '%[xy]mm|\sf(ld|st|add|mul)' "$O/disasm.txt" | wc -l | tr -d ' ')
say "check FPU/SSE instructions: $fpu"
[ "$fpu" = 0 ] || fail=1
python3 -I -c '
import re, sys
f = sorted((int(m.group(1), 16) for m in re.finditer(r"subq\s+\$0x([0-9a-f]+), %rsp", open(sys.argv[1]).read())), reverse=True)
print("\n".join(map(str, f[:5])))' "$O/disasm.txt" > "$O/frames.txt" || true
say "largest stack frames (bytes): $(tr '\n' ' ' < "$O/frames.txt")"
CLASSES=$(sed -n '/#define NVGA_KEXT_CLASSES/,/^$/p' "$X/NVGAccelerator.h" | grep -o '[A-Za-z0-9]*=[A-Za-z0-9]*')
ARGS=(); for c in $CLASSES; do ARGS+=(--class "$c"); done
python3 -I "$A/tools/check_vtable_obj.py" "$A/interop/iofam2-$IOFAM.json" "$X/gen/iofam2_$IOFAM.h" \
    --sdk "$SDK" --cxx "xcrun clang++" --keep "$O/probe" > "$O/check-probe.txt" 2>&1 \
  && say "check vtables (family probe): $(tail -1 "$O/check-probe.txt")" \
  || { say "check vtables (family probe): FAIL (check-probe.txt)"; fail=1; }
python3 -I "$A/tools/check_vtable_obj.py" "$A/interop/iofam2-$IOFAM.json" "$X/gen/iofam2_$IOFAM.h" \
    --obj "$O/obj/NVGAccelerator.o" "${ARGS[@]}" > "$O/check-kext.txt" 2>&1 \
  && say "check vtables (kext classes): $(tail -1 "$O/check-kext.txt")" \
  || { say "check vtables (kext classes): FAIL (check-kext.txt)"; fail=1; }
# A8: the classes of nvga_fam_ctx.cpp, whose vtables are in its own object (nvga_fam.h, NVGA_FAM_CTX_CLASSES)
CLASSES=$(sed -n '/#define NVGA_FAM_CTX_CLASSES/,/^$/p' "$X/nvga_fam.h" | grep -o '[A-Za-z0-9]*=[A-Za-z0-9]*')
ARGS=(); for c in $CLASSES; do ARGS+=(--class "$c"); done
python3 -I "$A/tools/check_vtable_obj.py" "$A/interop/iofam2-$IOFAM.json" "$X/gen/iofam2_$IOFAM.h" \
    --obj "$O/obj/nvga_fam_ctx.o" "${ARGS[@]}" > "$O/check-fam-ctx.txt" 2>&1 \
  && say "check vtables (A8 contexts): $(tail -1 "$O/check-fam-ctx.txt")" \
  || { say "check vtables (A8 contexts): FAIL (check-fam-ctx.txt)"; fail=1; }
# 0.6.0: the RMT front for sandboxed openers (nvga_fam_rmc_kext.cpp), an IOAccelSharedUserClient2 by class
python3 -I "$A/tools/check_vtable_obj.py" "$A/interop/iofam2-$IOFAM.json" "$X/gen/iofam2_$IOFAM.h" \
    --obj "$O/obj/nvga_fam_rmc_kext.o" --class NVGARMTClient=IOAccelSharedUserClient2 > "$O/check-rmt.txt" 2>&1 \
  && say "check vtables (RMT front): $(tail -1 "$O/check-rmt.txt")" \
  || { say "check vtables (RMT front): FAIL (check-rmt.txt)"; fail=1; }
(cd "$O" && shasum -a 256 NVGAccelerator.kext/Contents/MacOS/NVGAccelerator NVGAccelerator.kext/Contents/Info.plist > SHA256SUMS)
[ "$fail" = 0 ] && say "NVGA A3m BUILD PASS" || say "NVGA A3m BUILD FAIL"
exit $fail
