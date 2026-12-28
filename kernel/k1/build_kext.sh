#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# K1: build NVGRM as a kext bundle (XnuNvgRM.kext) on the Mac, and check it without loading it.
#
#   kernel/k1/build_kext.sh OGKM_TREE OUT_DIR [--uvm]
#
# --uvm (K-UVM U2): also link NVIDIA's nvidia-uvm and nv_uvm_interface.c (MIT, unmodified) on ukc, our Linux layer
# (kernel/uvm/ukc/build_uvm_ukc.sh, the U1 gate), with kernel/uvm/glue in place of kernel/xnu/src/nvxnu_uvm_absent.c.
# Without it the kext is the same as before U2: no /dev/nvidia-uvm.
#
# OGKM_TREE is NVIDIA's unmodified open-gpu-kernel-modules tree at a supported tag (620.85.02 by default).
# Steps, each logged to OUT_DIR/build.log; the summary is OUT_DIR/k1-build.txt:
#   1. K0c: NVIDIA's RM as Mach-O kernel objects (kernel/k0c/build_rm_macho.sh), reused when OUT_DIR/k0c is complete.
#   2. K0e/K0f: the XNU layer, both sides (kernel/xnu/build_layer.sh).
#   3. kmod_info (the bundle's start and stop routines), then one kext executable: -kext with libkmod, libkmodc++ and
#      libcc_kext, as Xcode links a kext.
#   4. The bundle: Info.plist from kernel/xnu/kext/Info.plist.in, plutil -lint, ad-hoc signature, SHA256SUMS.
#   5. Checks, none of which loads anything: every undefined symbol resolves in the libraries OSBundleLibraries names
#      (kmutil libraries; kextlibs before macOS 11), kmod_info is present, no x87/SSE/AVX instruction in the linked
#      objects (XNU does not save the FPU state for kernel code), the largest stack frames (XNU kernel stacks are
#      16 KiB), and kmutil print-diagnostics (kextutil -n -t before macOS 11).
# Nothing is installed, nothing is copied to /Library/Extensions or to any EFI partition, nothing is loaded.
set -uo pipefail
PATH=/usr/bin:/bin:/usr/sbin:/sbin
[ "$(uname -s)" = Darwin ] || { echo "build_kext.sh: the kext links only on the Mac (Kernel.framework)"; exit 2; }
T=$(cd "${1:?OGKM_TREE}" && pwd) || exit 2
mkdir -p "${2:?OUT_DIR}" && O=$(cd "$2" && pwd) || exit 2
UVM=0; case "${3:-}" in --uvm) UVM=1;; "") ;; *) echo "build_kext.sh: unknown option $3"; exit 2;; esac
R=$(cd "$(dirname "$0")/../.." && pwd)
X=$R/kernel/xnu
ID=com.theformidable.xnu-nvg.NVGRM
VER=$(sed -n 's/^NVIDIA_VERSION *= *//p' "$T/version.mk")
LOG=$O/build.log; SUM=$O/k1-build.txt
: > "$LOG"; : > "$SUM"
say() { echo "$*" | tee -a "$SUM"; }
die() { say "STOP: $*"; exit 1; }
case "$VER" in 620.70.06|620.85.02) ;; *) die "unsupported NVIDIA tree version: $VER";; esac
FW_DIR=$(printenv NVG_FIRMWARE_DIR 2>/dev/null || true)
[ -n "$FW_DIR" ] || FW_DIR="$R/vendor-local/$VER/firmware"
[ -d "$FW_DIR" ] || [ -n "$(printenv NVG_FIRMWARE_DIR 2>/dev/null || true)" ] || FW_DIR="/Library/Application Support/xnu-nvg/firmware/$VER"   # installed by install_firmware.sh
FW_PROFILE_DIR="$O/generated-firmware"; FW_PROFILE="$FW_PROFILE_DIR/nvxnu_firmware_profile.h"
mkdir -p "$FW_PROFILE_DIR"
python3 "$R/kernel/k1/gen_firmware_profile.py" --version "$VER" --firmware-dir "$FW_DIR" --output "$FW_PROFILE" >> "$O/build.log" 2>&1 || die "firmware profile validation failed ($FW_DIR)"
say "firmware profile: $VER, generated from verified files in $FW_DIR"
say "K1 build $(date -u +%FT%TZ) repo $(git -C "$R" rev-parse --short HEAD 2>/dev/null) dirty=$(git -C "$R" status --porcelain 2>/dev/null | wc -l | tr -d ' ')"
say "sdk $(xcrun --show-sdk-version) $(xcrun clang --version | head -1)"

# 1-2 -----------------------------------------------------------------------------------------------------------------
if [ -f "$O/k0c/nv-kernel-macho.o" ] && [ ! -s "$O/k0c/failed.txt" ] &&
   [ "$(cat "$O/k0c/patches.sha" 2>/dev/null)" = "$(cat "$R"/kernel/k0c/patches/*.patch | cksum)" ]; then say "k0c: reused $O/k0c"
else
  rm -rf "$O/k0c"
  bash "$R/kernel/k0c/build_rm_macho.sh" "$T" "$O/k0c" >> "$LOG" 2>&1 || die "K0c failed (build.log)"
  [ ! -s "$O/k0c/failed.txt" ] || die "K0c: $(wc -l < "$O/k0c/failed.txt") RM units failed (k0c/errors.log)"
  say "k0c: $(ls "$O/k0c/obj" | wc -l | tr -d ' ') RM objects"
fi
rm -rf "$O/layer"
bash "$X/build_layer.sh" "$T" "$O/k0c" "$O/layer" "$FW_PROFILE" "$VER" >> "$LOG" 2>&1 || die "layer script failed (build.log)"
[ ! -s "$O/layer/failed.txt" ] || die "layer: $(cat "$O/layer/failed.txt" | tr '\n' ' ') (layer/errors.log)"
say "layer: $(ls "$O/layer/obj" | wc -l | tr -d ' ') objects"
# K-UVM: nvidia-uvm on ukc and the glue, or the absent backend. nvidia-uvm's nvstatus.c is NVIDIA's
# src/common/shared/nvstatus/nvstatus.c, which the RM already links (nvstatusToString): one kext, one copy.
uvmobjs=()
if [ "$UVM" = 1 ]; then
  rm -rf "$O/uvm"
  bash "$R/kernel/uvm/ukc/build_uvm_ukc.sh" "$T" "$O/uvm" >> "$LOG" 2>&1 || die "UVM gate failed (build.log, uvm/err)"
  for o in "$O"/uvm/obj/*.o "$O"/uvm/ukc/*.o; do [ "$(basename "$o")" = nvstatus.o ] || uvmobjs+=("$o"); done
  say "uvm: ${#uvmobjs[@]} objects (nvidia-uvm, nv_uvm_interface, ukc, glue)"
fi
layerobjs=(); for o in "$O"/layer/obj/*.o; do
  [ "$UVM" = 1 ] && [ "$(basename "$o")" = nvxnu_uvm_absent.o ] && continue; layerobjs+=("$o"); done

# 3 -------------------------------------------------------------------------------------------------------------------
cat > "$O/kmod_info.c" <<EOC
/* Generated by kernel/k1/build_kext.sh: what Xcode writes for a kext (the bundle's kmod_info and its two routines). */
#include <mach/mach_types.h>
#include <mach/kmod.h>
extern kern_return_t _start(kmod_info_t *, void *);
extern kern_return_t _stop(kmod_info_t *, void *);
extern kern_return_t nvxnu_kext_start(kmod_info_t *, void *);
extern kern_return_t nvxnu_kext_stop(kmod_info_t *, void *);
__attribute__((visibility("default"))) KMOD_EXPLICIT_DECL($ID, "$VER", _start, _stop)
__private_extern__ kmod_start_func_t *_realmain = nvxnu_kext_start;
__private_extern__ kmod_stop_func_t *_antimain = nvxnu_kext_stop;
__private_extern__ int _kext_apple_cc = __APPLE_CC__;
EOC
KH="$(xcrun --show-sdk-path)/System/Library/Frameworks/Kernel.framework/Headers"
xcrun clang -arch x86_64 -mmacosx-version-min=13.0 -mkernel -DKERNEL -isystem "$KH" -Wall -Werror \
  -c "$O/kmod_info.c" -o "$O/kmod_info.o" >> "$LOG" 2>&1 || die "kmod_info.c"
B=$O/XnuNvgRM.kext; rm -rf "$B"; mkdir -p "$B/Contents/MacOS"
# NVIDIA's gcc_helper.c gives the Linux build memset/memcpy as jumps to os_mem_set/os_mem_copy; in a kext those names
# must stay the kernel's (libkern exports both), because the layer's os_mem_set/os_mem_copy call memset/memcpy. Linked
# in, memset -> os_mem_set -> memset is an endless jump loop: the first boot hung in kmod start (2026-12-04, D-K23).
objs=(); for o in "$O"/k0c/obj/*.o; do case "$(basename "$o")" in *_gcc_helper.o) continue;; esac; objs+=("$o"); done
xcrun clang -arch x86_64 -mmacosx-version-min=13.0 -nostdlib -Xlinker -kext -Xlinker -export_dynamic \
  "$O/kmod_info.o" "${objs[@]}" "${layerobjs[@]}" ${uvmobjs[@]+"${uvmobjs[@]}"} -lkmodc++ -lkmod -lcc_kext \
  -o "$B/Contents/MacOS/XnuNvgRM" >> "$LOG" 2>&1 || die "kext link failed (build.log)"
say "executable: $(stat -f %z "$B/Contents/MacOS/XnuNvgRM") bytes"

# 4 -------------------------------------------------------------------------------------------------------------------
sed -e "s/@BUNDLE_ID@/$ID/g" -e "s/@NVIDIA_VERSION@/$VER/g" "$X/kext/Info.plist.in" > "$B/Contents/Info.plist"
grep -q "@[A-Z_][A-Z_]*@" "$B/Contents/Info.plist" && die "unexpanded Info.plist placeholder"
/usr/libexec/PlistBuddy -c "Print :CFBundleVersion" "$B/Contents/Info.plist" 2>/dev/null | grep -qx "$VER" || die "RM Info.plist version does not match OGKM $VER"
plutil -lint "$B/Contents/Info.plist" >> "$LOG" 2>&1 || die "Info.plist does not parse"
codesign --force --sign - "$B" >> "$LOG" 2>&1 || say "warning: ad-hoc signature failed (OpenCore does not need it)"
(cd "$O" && shasum -a 256 XnuNvgRM.kext/Contents/MacOS/XnuNvgRM XnuNvgRM.kext/Contents/Info.plist > SHA256SUMS)
say "bundle: $B ($ID $VER)"

# 5 -------------------------------------------------------------------------------------------------------------------
fail=0
E=$B/Contents/MacOS/XnuNvgRM
xcrun nm -m "$E" > "$O/nm-m.txt"  # to a file: "nm | grep -q" fails under pipefail when grep stops reading early
grep -q ' external _kmod_info$' "$O/nm-m.txt" && say "check kmod_info: present" || { say "check kmod_info: MISSING"; fail=1; }
# Libraries. Since macOS 11 the library kexts have no executable on disk (their symbols live in the boot kernel
# collection), so kextlibs finds nothing there and reports every symbol as unresolved: ask kmutil, which reads the
# collection. kextlibs is the fallback on older systems.
if command -v kmutil >/dev/null && kmutil libraries -p "$B" -a x86_64 --undef-symbols > "$O/libraries.txt" 2>&1 \
     && kmutil libraries -p "$B" -a x86_64 --xml > "$O/libraries.xml" 2>&1; then
  # every symbol line names the collection and library that define it; a line without " in " found no library
  grep -E $'^\t+_' "$O/libraries.txt" | grep -v ' in ' | sed -E 's/^[[:space:]]+//' > "$O/unresolved.txt"
  # D-K44: kmutil also leaves out, silently, a symbol no library exports (IODeviceMemory::metaClass on 24H241: the
  # boot linker then made up its address and the RM panicked by chance of the slide). Every undefined symbol of the
  # executable must be named with its library.
  grep -E $'^\t+_.* in ' "$O/libraries.txt" | sed -E 's/^[[:space:]]+//; s/ in .*//' | sort -u > "$O/resolved-names.txt"
  xcrun nm -u "$E" | sort -u | comm -23 - "$O/resolved-names.txt" >> "$O/unresolved.txt"
  found=$(grep -cE $'^\t+_.* in ' "$O/libraries.txt" || true)
  undef=$(wc -l < "$O/unresolved.txt" | tr -d ' ')
  say "check libraries (kmutil): $found symbols resolved, $undef unresolved (libraries.txt, unresolved.txt)"
  [ "$undef" = 0 ] && [ "${found:-0}" != 0 ] || fail=1
  libs=$(sed -n 's|.*<key>\(com\.apple\.[^<]*\)</key>.*|\1|p' "$O/libraries.xml" | sort -u)
elif command -v kextlibs >/dev/null; then
  kextlibs -xml -undef-symbols "$B" > "$O/kextlibs.txt" 2>&1; rc=$?
  grep -E '^\s*_' "$O/kextlibs.txt" | sed -E 's/^[[:space:]]+//' > "$O/unresolved.txt"
  undef=$(wc -l < "$O/unresolved.txt" | tr -d ' ')
  say "check kextlibs: rc $rc, unresolved symbols $undef (kextlibs.txt, unresolved.txt)"
  [ "$rc" = 0 ] && [ "$undef" = 0 ] || fail=1
  libs=$(sed -n 's|.*<key>\(com\.apple\.[^<]*\)</key>.*|\1|p' "$O/kextlibs.txt" | sort -u)
else say "check libraries: neither kmutil nor kextlibs"; libs=; fi
# the libraries the symbols come from must all be in OSBundleLibraries
for lib in $libs; do
  /usr/libexec/PlistBuddy -c "Print :OSBundleLibraries:$lib" "$B/Contents/Info.plist" >/dev/null 2>&1 \
    || { say "check OSBundleLibraries: $lib needed and not declared"; fail=1; }
done
[ -z "$libs" ] || say "check OSBundleLibraries: $(echo $libs | wc -w | tr -d ' ') libraries needed, all declared unless listed above"
# FPU: disassemble the linked objects, not the executable. ld -kext drops LC_DATA_IN_CODE, so in the executable the
# jump tables clang leaves in __text decode as junk (x87 fdiv among it); the objects still mark them as data.
xcrun llvm-objdump --macho -d --no-show-raw-insn "$O/kmod_info.o" "$O"/k0c/obj/*.o "${layerobjs[@]}" ${uvmobjs[@]+"${uvmobjs[@]}"} \
  > "$O/disasm-objects.txt" 2>/dev/null
FPRE='%[xyz]mm[0-9]|\bf(ld|st|stp|add|mul|div|sub|ild|istp|xch|chs|divr|subr|comp?|ucomp?)[lsqt]?\b'
# match the instruction, not the address column before it (address 0xfadd prints as "fadd:")
fp=$(grep -v '@ KIND_' "$O/disasm-objects.txt" | sed -E 's/^[[:space:]]*[0-9a-f]+:[[:space:]]*//' | grep -cE "$FPRE" || true)
say "check FPU/SSE instructions (objects, jump tables excluded): ${fp:-0}"
: > "$O/fpu-functions.txt"
if [ "${fp:-0}" != 0 ]; then
  FPRE="$FPRE" perl -ne 'if (/^(_\w+):$/) { $f = $1 } elsif (!/\@ KIND_/ && s/^\s*[0-9a-f]+:\s*// && /$ENV{FPRE}/) { $c{$f}++ }
    END { print "$c{$_} $_\n" for keys %c }' "$O/disasm-objects.txt" | sort -rn | head -20 > "$O/fpu-functions.txt"
  say "  functions with FPU/SSE (fpu-functions.txt): $(head -5 "$O/fpu-functions.txt" | tr '\n' ' ')"
  fail=1
fi
# frames: the immediate of "subq $N, %rsp" in each function's prologue
xcrun otool -tvV "$E" > "$O/disasm.txt" 2>/dev/null
perl -ne 'if (/^(_\w+):$/) { $f = $1 } elsif (/subq\s+\$0x([0-9a-f]+), %rsp/) { $v = hex $1; $m{$f} = $v if $v > ($m{$f} // 0) }
  END { print "$m{$_} $_\n" for keys %m }' "$O/disasm.txt" 2>/dev/null | sort -rn | head -25 > "$O/frames.txt"
say "check largest stack frames (bytes, frames.txt): $(head -5 "$O/frames.txt" | tr '\n' ' ')"
big=$(awk '$1>4096' "$O/frames.txt" | wc -l | tr -d ' ')
[ "$big" = 0 ] || say "  warning: $big functions use more than 4 KiB of stack in one frame"
# kextutil is a kmutil shim since macOS 11 and has no -n; kmutil print-diagnostics checks without staging or loading
# (unprivileged it reports the bundle's ownership and ad-hoc signature, which OpenCore injection does not need)
if command -v kmutil >/dev/null; then
  kmutil print-diagnostics -p "$B" -a x86_64 > "$O/diagnostics.txt" 2>&1; rc=$?
  say "check kmutil print-diagnostics: rc $rc, $(grep -m1 '^Dependencies:' "$O/diagnostics.txt" || echo 'Dependencies: ?') (diagnostics.txt, no staging, no load)"
  grep -q '^Dependencies: OK' "$O/diagnostics.txt" || fail=1
elif command -v kextutil >/dev/null; then
  kextutil -n -t -print-diagnostics "$B" > "$O/kextutil.txt" 2>&1; say "check kextutil -n -t: rc $? (kextutil.txt, no load)"
fi
# NVGDisplay links against these (kernel/display/d0/nvgdisplay-layer-needs-macho.txt when present)
need=nvidia_get_rm_ops
[ -f "$X/../display/d0/nvgdisplay-layer-needs-macho.txt" ] && \
  need="$need $(grep -E '^nvxnu_kpi_[A-Za-z0-9_]+$' "$X/../display/d0/nvgdisplay-layer-needs-macho.txt" | sort -u | tr '\n' ' ')"
xcrun nm -gU "$E" > "$O/nm-gU.txt"
awk '{print $3}' "$O/nm-gU.txt" | sed 's/^_//' | sort -u > "$O/exports.txt"
miss=0; for s in $need; do grep -qx "$s" "$O/exports.txt" || { say "  export missing: $s"; miss=$((miss + 1)); }; done
say "check exports for NVGDisplay: $(echo $need | wc -w | tr -d ' ') needed, $miss missing (exports.txt)"
[ "$miss" = 0 ] || fail=1
# D-K23: no global the kernel also defines may be defined here (only _kmod_info): a local definition wins at link time,
# so the kext's own calls never reach the kernel's. Against the kernel binary when present, and always against the C
# runtime names libkern exports.
CRT="_memset _memcpy _memmove _memcmp _bzero _bcopy _bcmp _strlen _strnlen _strcmp _strncmp _strcpy _strncpy _strlcpy
 _strlcat _strchr _strrchr _strstr _strtol _strtoul _snprintf _vsnprintf _scnprintf _sprintf _printf _vprintf _kprintf
 _IOLog _IOLogv _panic _PE_parse_boot_argn __os_log_internal ___stack_chk_fail ___stack_chk_guard"
awk '{print $3}' "$O/nm-gU.txt" | sort -u > "$O/defined.txt"
{ printf '%s\n' $CRT
  for k in /System/Library/Kernels/kernel "${KERNEL_BIN:-}"; do if [ -f "$k" ]; then xcrun nm -gU "$k" 2>/dev/null | awk '{print $3}' || true; fi; done
} | grep -vx _kmod_info | sort -u > "$O/kernel-defined.txt"
comm -12 "$O/defined.txt" "$O/kernel-defined.txt" > "$O/collisions.txt"
ncol=$(wc -l < "$O/collisions.txt" | tr -d ' ')
say "check globals also defined by the kernel: $ncol (collisions.txt) $(head -8 "$O/collisions.txt" | tr '\n' ' ')"
[ "$ncol" = 0 ] || fail=1
[ "$fail" = 0 ] && say "K1 BUILD PASS" || say "K1 BUILD FAIL"
exit $fail
