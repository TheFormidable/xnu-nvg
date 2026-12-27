#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# NVGDisplay D2: build NVGDisplay.kext on the Mac and check it against the NVGRM kext it links to, without loading
# anything. Same steps and checks as kernel/k1/build_kext.sh (K1), for the display kext (D-D2: separate kext).
#
#   kernel/display/build_kext.sh OGKM_TREE NVGRM_OUT OUT_DIR
#
# OGKM_TREE  NVIDIA's open-gpu-kernel-modules at the selected supported tag, unmodified.
# NVGRM_OUT  kernel/k1/build_kext.sh's OUT_DIR: XnuNvgRM.kext, built from a tree that has kernel/xnu/src/nvxnu_modeset.c
#            (nvidia_get_rm_ops), so that NVGDisplay's NVGRM symbols can be checked against what that kext exports.
# Steps, logged to OUT_DIR/build.log; the summary is OUT_DIR/d2-build.txt:
#   1. D0: NVIDIA's NVKMS core as Mach-O kernel objects (d0/build_nvkms_macho.sh), reused when OUT_DIR/d0 is complete.
#   2. D1: the display layer, both sides (xnu/build_display.sh).
#   3. kmod_info, then one kext executable (-kext with libkmod, libkmodc++, libcc_kext), as K1.
#   4. The bundle: Info.plist from xnu/kext/Info.plist.in (OSBundleLibraries: the matching NVGRM build and the KPIs), plutil
#      -lint, ad-hoc signature, SHA256SUMS.
#   5. Checks: kmod_info present; the exports NVGFramebuffer links (nvKmsKapiGetFunctionsTable, nvg_display_mem_bar1,
#      nvg_display_mem_bar1_put); every undefined symbol resolves either in Apple's KPI libraries (kmutil libraries;
#      kextlibs before macOS 11) or in XnuNvgRM's exports; no x87/SSE/AVX instruction in the linked objects; the
#      largest stack frames; kmutil print-diagnostics (kextutil -n -t before macOS 11). As kernel/k1/build_kext.sh.
# Nothing is installed, copied to /Library/Extensions or to an EFI partition, and nothing is loaded.
set -uo pipefail
# xz (the shader blobs, as NVIDIA's Makefile) is not part of macOS: MacPorts or Homebrew, after the system paths
PATH=/usr/bin:/bin:/usr/sbin:/sbin:/opt/homebrew/bin:/usr/local/bin:/opt/local/bin
[ "$(uname -s)" = Darwin ] || { echo "build_kext.sh: the kext links only on the Mac (Kernel.framework)"; exit 2; }
T=$(cd "${1:?OGKM_TREE}" && pwd) || exit 2
G=$(cd "${2:?NVGRM_OUT}" && pwd) || exit 2
mkdir -p "${3:?OUT_DIR}" && O=$(cd "$3" && pwd) || exit 2
R=$(cd "$(dirname "$0")/../.." && pwd)
X=$R/kernel/display
ID=com.theformidable.xnu-nvg.NVGDisplay
RMID=com.theformidable.xnu-nvg.NVGRM
KPI=8.0.0
VER=$(sed -n 's/^NVIDIA_VERSION *= *//p' "$T/version.mk")
RMK=$G/XnuNvgRM.kext; RMX=$RMK/Contents/MacOS/XnuNvgRM
LOG=$O/build.log; SUM=$O/d2-build.txt
: > "$LOG"; : > "$SUM"
say() { echo "$*" | tee -a "$SUM"; }
die() { say "STOP: $*"; exit 1; }
case "$VER" in 620.70.06|620.85.02) ;; *) die "unsupported NVIDIA tree version: $VER";; esac
command -v xz >/dev/null || die "xz not found (MacPorts or Homebrew): NVKMS's shader blobs are xz streams"
[ -f "$RMX" ] || die "no XnuNvgRM.kext in $G (kernel/k1/build_kext.sh first)"
rmid=$(/usr/libexec/PlistBuddy -c 'Print :CFBundleIdentifier' "$RMK/Contents/Info.plist" 2>/dev/null)
[ "$rmid" = "$RMID" ] || die "$RMK is $rmid, not $RMID"
rmver=$(/usr/libexec/PlistBuddy -c 'Print :CFBundleVersion' "$RMK/Contents/Info.plist" 2>/dev/null)
[ "$rmver" = "$VER" ] || die "$RMK is NVIDIA $rmver, but NVGDisplay sources are $VER; rebuild XnuNvgRM from the same OGKM tree"
say "D2 build $(date -u +%FT%TZ) repo $(git -C "$R" rev-parse --short HEAD 2>/dev/null) dirty=$(git -C "$R" status --porcelain 2>/dev/null | wc -l | tr -d ' ')"
say "sdk $(xcrun --show-sdk-version) $(xcrun clang --version | head -1)"
say "NVGRM $RMK sha256 $(shasum -a 256 "$RMX" | cut -c1-16)"

# 1-2 -----------------------------------------------------------------------------------------------------------------
d0_complete() {
  [ -s "$O/d0/undefined.txt" ] && [ ! -s "$O/d0/failed.txt" ] && [ -n "$(ls "$O/d0/obj" 2>/dev/null)" ] || return 1
  for a in turing ampere hopper blackwell gb20x; do [ -s "$O/d0/${a}_shaders.xz" ] || return 1; done
  [ "$(cat "$O/d0/patches.sha" 2>/dev/null)" = "$(shasum -a 256 "$X/patches/615-viewport-scaling.patch" | cut -d' ' -f1)" ] || return 1
}
if d0_complete; then
  say "d0: reused $O/d0"
else
  rm -rf "$O/d0"
  bash "$X/d0/build_nvkms_macho.sh" "$T" "$O/d0" >> "$LOG" 2>&1 || die "D0 failed (build.log)"
  [ ! -s "$O/d0/failed.txt" ] || die "D0: $(wc -l < "$O/d0/failed.txt") NVKMS units failed (d0/errors.log)"
  d0_complete || die "D0 incomplete (an empty shader blob or no undefined.txt; build.log)"
  say "d0: $(ls "$O/d0/obj" | wc -l | tr -d ' ') NVKMS objects"
fi
rm -rf "$O/layer"
bash "$X/xnu/build_display.sh" "$T" "$O/d0" "$O/layer" >> "$LOG" 2>&1
[ ! -s "$O/layer/failed.txt" ] || die "layer: $(tr '\n' ' ' < "$O/layer/failed.txt") (layer/errors.log)"
[ -f "$O/layer/obj/nvgd_service.o" ] || die "layer: the XNU side was not built"
say "layer: $(ls "$O/layer/obj" | wc -l | tr -d ' ') objects; core still undefined: $(tr '\n' ' ' < "$O/layer/core-still-undefined.txt")"

# 3 -------------------------------------------------------------------------------------------------------------------
cat > "$O/kmod_info.c" <<EOC
/* Generated by kernel/display/build_kext.sh: what Xcode writes for a kext (kmod_info and its two routines). */
#include <mach/mach_types.h>
#include <mach/kmod.h>
extern kern_return_t _start(kmod_info_t *, void *);
extern kern_return_t _stop(kmod_info_t *, void *);
extern kern_return_t nvgd_kext_start(kmod_info_t *, void *);
extern kern_return_t nvgd_kext_stop(kmod_info_t *, void *);
__attribute__((visibility("default"))) KMOD_EXPLICIT_DECL($ID, "$VER", _start, _stop)
__private_extern__ kmod_start_func_t *_realmain = nvgd_kext_start;
__private_extern__ kmod_stop_func_t *_antimain = nvgd_kext_stop;
__private_extern__ int _kext_apple_cc = __APPLE_CC__;
EOC
KH="$(xcrun --show-sdk-path)/System/Library/Frameworks/Kernel.framework/Headers"
xcrun clang -arch x86_64 -mmacosx-version-min=13.0 -mkernel -DKERNEL -isystem "$KH" -Wall -Werror \
  -c "$O/kmod_info.c" -o "$O/kmod_info.o" >> "$LOG" 2>&1 || die "kmod_info.c"
B=$O/NVGDisplay.kext; rm -rf "$B"; mkdir -p "$B/Contents/MacOS"
xcrun clang -arch x86_64 -mmacosx-version-min=13.0 -nostdlib -Xlinker -kext -Xlinker -export_dynamic \
  "$O/kmod_info.o" "$O"/d0/obj/*.o "$O"/layer/obj/*.o -lkmodc++ -lkmod -lcc_kext \
  -o "$B/Contents/MacOS/NVGDisplay" >> "$LOG" 2>&1 || die "kext link failed (build.log)"
say "executable: $(stat -f %z "$B/Contents/MacOS/NVGDisplay") bytes"

# 4 -------------------------------------------------------------------------------------------------------------------
sed -e "s/@DISPLAY_BUNDLE_ID@/$ID/g" -e "s/@NVGRM_BUNDLE_ID@/$RMID/g" \
    -e "s/@NVIDIA_VERSION@/$VER/g" -e "s/@KPI_VERSION@/$KPI/g" \
  "$X/xnu/kext/Info.plist.in" > "$B/Contents/Info.plist"
grep -qE '@[A-Z_]+@' "$B/Contents/Info.plist" && die "Info.plist still has a @...@ value"
displayver=$(/usr/libexec/PlistBuddy -c 'Print :CFBundleVersion' "$B/Contents/Info.plist" 2>/dev/null)
depver=$(/usr/libexec/PlistBuddy -c "Print :OSBundleLibraries:$RMID" "$B/Contents/Info.plist" 2>/dev/null)
[ "$displayver" = "$VER" ] && [ "$depver" = "$VER" ] || die "NVGDisplay bundle/dependency versions do not match OGKM $VER"
plutil -lint "$B/Contents/Info.plist" >> "$LOG" 2>&1 || die "Info.plist does not parse"
codesign --force --sign - "$B" >> "$LOG" 2>&1 || say "warning: ad-hoc signature failed (OpenCore does not need it)"
(cd "$O" && shasum -a 256 NVGDisplay.kext/Contents/MacOS/NVGDisplay NVGDisplay.kext/Contents/Info.plist > SHA256SUMS)
say "bundle: $B ($ID $VER, needs $RMID $VER)"

# 5 -------------------------------------------------------------------------------------------------------------------
fail=0
E=$B/Contents/MacOS/NVGDisplay
# nm to files first: with pipefail, "nm | grep -q" fails when grep closes the pipe early (SIGPIPE in nm)
xcrun nm -m "$E" > "$O/nm-m.txt" 2>&1; xcrun nm -gU "$E" > "$O/nm-exports.txt" 2>&1
grep -q '_kmod_info$' "$O/nm-m.txt" && say "check kmod_info: present" || { say "check kmod_info: MISSING"; fail=1; }
for s in nvKmsKapiGetFunctionsTable nvg_display_mem_bar1 nvg_display_mem_bar1_put; do
  grep -q " _$s$" "$O/nm-exports.txt" && say "export $s: yes" || { say "export $s: MISSING"; fail=1; }
done
# what NVGDisplay needs from NVGRM: its undefined symbols that NVGRM exports, and none that NVGRM lacks
xcrun nm -u "$E" | sed 's/^ *//' | sort -u > "$O/undefined.txt"
xcrun nm -gU "$RMX" | awk '{print $NF}' | sort -u > "$O/nvgrm-exports.txt"
comm -12 "$O/undefined.txt" "$O/nvgrm-exports.txt" > "$O/from-nvgrm.txt"
say "from NVGRM: $(wc -l < "$O/from-nvgrm.txt" | tr -d ' ') symbols (from-nvgrm.txt)"
# D-K23 (K1, 2026-12-04): only NVGRM's own interface may come from NVGRM. An NVGRM built before D-K23 exported NVIDIA's
# gcc_helper memset/memcpy (an endless jump loop); anything else from NVGRM would shadow the kernel's definition too.
grep -vE '^_(nvidia_|nvxnu_|rm_|nv_|os_|NV|nvKms)' "$O/from-nvgrm.txt" > "$O/from-nvgrm-foreign.txt" || true
[ -s "$O/from-nvgrm-foreign.txt" ] && { say "check NVGRM symbols outside its interface: $(head -10 "$O/from-nvgrm-foreign.txt" | tr '\n' ' ')(rebuild XnuNvgRM after D-K23)"; fail=1; }
CRT="_memset _memcpy _memmove _memcmp _bzero _bcopy _bcmp _strlen _strnlen _strcmp _strncmp _strcpy _strncpy _strlcpy
 _strlcat _strchr _strrchr _strstr _snprintf _vsnprintf _sprintf _printf _vprintf _kprintf _IOLog _IOLogv _panic
 _PE_parse_boot_argn"
awk '{print $NF}' "$O/nm-exports.txt" | sort -u > "$O/defined.txt"
printf '%s\n' $CRT | sort -u > "$O/crt.txt"
comm -12 "$O/defined.txt" "$O/crt.txt" > "$O/collisions.txt"
[ -s "$O/collisions.txt" ] && { say "check globals also defined by the kernel: $(tr '\n' ' ' < "$O/collisions.txt")"; fail=1; } \
  || say "check globals also defined by the kernel: 0"
for s in _nvidia_get_rm_ops _nvxnu_kpi_alloc; do
  grep -qx "$s" "$O/nvgrm-exports.txt" || { say "check NVGRM exports $s: NO (NVGRM built without nvxnu_modeset.c?)"; fail=1; }
done
# Apple's KPIs: on macOS 11+ the library kexts live only in the kernel collection, so kextlibs reports every symbol
# unresolved; kmutil reads the collection. NVGRM is not in any collection: what kmutil cannot place must be one of
# XnuNvgRM's exports.
libs=
# kmutil may exit non-zero while NVGRM's symbols are unplaced: its listing is used whenever it lists symbols
if command -v kmutil >/dev/null; then
  kmutil libraries -p "$B" -a x86_64 --undef-symbols > "$O/libraries.txt" 2>&1
  kmutil libraries -p "$B" -a x86_64 --xml > "$O/libraries.xml" 2>&1
fi
if [ -s "$O/libraries.txt" ] && grep -qE $'^\t+_' "$O/libraries.txt"; then
  grep -E $'^\t+_' "$O/libraries.txt" | grep -v ' in ' | sed -E 's/^[[:space:]]+//; s/[[:space:]].*//' | sort -u \
    > "$O/not-in-kpis.txt"
  found=$(grep -cE $'^\t+_.* in ' "$O/libraries.txt" || true)
  libs=$(sed -n 's|.*<key>\(com\.apple\.[^<]*\)</key>.*|\1|p' "$O/libraries.xml" | sort -u)
  tool=kmutil
elif command -v kextlibs >/dev/null; then
  kextlibs -xml -undef-symbols "$B" > "$O/kextlibs.txt" 2>&1
  grep -E '^[[:space:]]*_' "$O/kextlibs.txt" | sed -E 's/^[[:space:]]+//; s/[[:space:]].*//' | sort -u > "$O/not-in-kpis.txt"
  found=?
  libs=$(sed -n 's|.*<key>\(com\.apple\.[^<]*\)</key>.*|\1|p' "$O/kextlibs.txt" | sort -u)
  tool=kextlibs
else tool=; fi
if [ -n "$tool" ]; then
  comm -23 "$O/not-in-kpis.txt" "$O/nvgrm-exports.txt" > "$O/unresolved.txt"
  say "check libraries ($tool): ${found} resolved in Apple's KPIs, $(wc -l < "$O/not-in-kpis.txt" | tr -d ' ') not, of which not exported by NVGRM $(wc -l < "$O/unresolved.txt" | tr -d ' ') (unresolved.txt)"
  [ -s "$O/unresolved.txt" ] && { say "  unresolved: $(head -20 "$O/unresolved.txt" | tr '\n' ' ')"; fail=1; }
else say "check libraries: neither kmutil nor kextlibs"; fi
# kmutil lists only the symbols it places: an undefined symbol in neither the KPIs nor NVGRM is missing from its
# listing, so the check above passes it. tools/check_kext_undef.sh compares nm -u against both (reinicio15).
u=$(bash "$R/tools/check_kext_undef.sh" "$B" "$RMK" 2>&1); say "check every undefined symbol resolves: $u"
case $u in "KEXT_UNDEF PASS"*) ;; *) fail=1;; esac
for lib in $libs; do
  /usr/libexec/PlistBuddy -c "Print :OSBundleLibraries:$lib" "$B/Contents/Info.plist" >/dev/null 2>&1 \
    || { say "check OSBundleLibraries: $lib needed and not declared"; fail=1; }
done
# FPU: the linked objects, not the executable (ld -kext drops LC_DATA_IN_CODE, so jump tables decode as junk there).
# The shader blobs are in __TEXT,__const and are not disassembled.
xcrun llvm-objdump --macho -d --no-show-raw-insn "$O/kmod_info.o" "$O"/d0/obj/*.o "$O"/layer/obj/*.o \
  > "$O/disasm-objects.txt" 2>/dev/null
FPRE='%[xyz]mm[0-9]|\bf(ld|st|stp|add|mul|div|sub|ild|istp|xch|chs|divr|subr|comp?|ucomp?)[lsqt]?\b'
fp=$(grep -v '@ KIND_' "$O/disasm-objects.txt" | sed -E 's/^[[:space:]]*[0-9a-f]+:[[:space:]]*//' | grep -cE "$FPRE" || true)
say "check FPU/SSE instructions (objects, jump tables excluded): ${fp:-0}"
: > "$O/fpu-functions.txt"
if [ "${fp:-0}" != 0 ]; then
  FPRE="$FPRE" perl -ne 'if (/^(_\w+):$/) { $f = $1 } elsif (!/\@ KIND_/ && s/^\s*[0-9a-f]+:\s*// && /$ENV{FPRE}/) { $c{$f}++ }
    END { print "$c{$_} $_\n" for keys %c }' "$O/disasm-objects.txt" | sort -rn | head -20 > "$O/fpu-functions.txt"
  say "  functions with FPU/SSE (fpu-functions.txt): $(head -5 "$O/fpu-functions.txt" | tr '\n' ' ')"
  fail=1
fi
xcrun otool -tvV "$E" > "$O/disasm.txt" 2>/dev/null
perl -ne 'if (/^(_\w+):$/) { $f = $1 } elsif (/subq\s+\$0x([0-9a-f]+), %rsp/) { $v = hex $1; $m{$f} = $v if $v > ($m{$f} // 0) }
  END { print "$m{$_} $_\n" for keys %m }' "$O/disasm.txt" 2>/dev/null | sort -rn | head -25 > "$O/frames.txt"
say "check largest stack frames (bytes, frames.txt): $(head -5 "$O/frames.txt" | tr '\n' ' ')"
big=$(awk '$1>4096' "$O/frames.txt" | wc -l | tr -d ' ')
[ "$big" = 0 ] || say "  warning: $big functions use more than 4 KiB of stack in one frame"
# kmutil print-diagnostics checks without staging or loading; NVGRM is not installed, so it is offered as a
# repository; a missing NVGRM dependency alone is reported, not counted as a failure (OpenCore injects both)
if command -v kmutil >/dev/null; then
  kmutil print-diagnostics -p "$B" -r "$G" -a x86_64 > "$O/diagnostics.txt" 2>&1; rc=$?
  say "check kmutil print-diagnostics (NVGRM from $G): rc $rc, $(grep -m1 '^Dependencies:' "$O/diagnostics.txt" || { grep -q 'xnu-nvg.NVGRM.*not found' "$O/diagnostics.txt" && echo 'Dependencies: not checked (NVGRM not installed; the symbol check above stands)'; } || echo 'Dependencies: ?') (diagnostics.txt, no staging, no load)"
elif command -v kextutil >/dev/null; then
  kextutil -n -t -print-diagnostics -d "$RMK" "$B" > "$O/kextutil.txt" 2>&1
  say "check kextutil -n -t (NVGRM as dependency): rc $? (kextutil.txt, no load)"
fi
[ "$fail" = 0 ] && say "D2 BUILD PASS" || say "D2 BUILD FAIL"
exit $fail
