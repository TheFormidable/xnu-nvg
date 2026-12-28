#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# K0c (pista K): compile NVIDIA's OS-independent RM (src/nvidia of open-gpu-kernel-modules, unmodified) as Mach-O
# kernel objects for x86_64 macOS, link them into one relocatable object and list what is still undefined: the exact
# set of symbols a XNU OS layer has to provide. Compiles only: nothing is linked into a kext, nothing is loaded.
#
#   kernel/k0c/build_rm_macho.sh OGKM_TREE OUT_DIR [JOBS]
#
# Takes NVIDIA's own compile lines (make -n), keeps every define and include, and only swaps the toolchain:
#   - clang for x86_64-apple-macos with -mkernel (macOS kernel code model; implies no red zone, no builtins)
#   - drops the GCC/Linux-only flags: -mcmodel=kernel, retpoline thunks, -fcf-protection, -mindirect-branch-register
#   - adds -DNV_UNIX: cpuopsys.h sets it from __unix__, which Apple targets do not define; the RM's unix glue
#     (arch/nvalloc/unix) is the side a XNU OS layer plugs into, as on Linux and FreeBSD
# On macOS it uses xcrun clang and ld -r; on Linux, clang -target x86_64-apple-macos13 and ld64.lld when present
# (otherwise it stops after compiling and reports the per-object undefined set from llvm-nm).
set -euo pipefail
PATCHES=$(cd "$(dirname "$0")/patches" && pwd)
T=$(cd "${1:?OGKM_TREE}" && pwd); O=$(mkdir -p "${2:?OUT_DIR}" && cd "$2" && pwd); J=${3:-$(getconf _NPROCESSORS_ONLN)}
R=$T/src/nvidia
if [ "$(uname -s)" = Darwin ]; then CC=(xcrun clang -arch x86_64 -mmacosx-version-min=13.0); NM=(xcrun nm); LDR=(xcrun ld -r -arch x86_64)
else CC=(clang -target x86_64-apple-macos13); NM=(llvm-nm); LDR=(); command -v ld64.lld >/dev/null && LDR=(ld64.lld -r -arch x86_64 -platform_version macos 13.0 13.0); fi
cd "$R"
# Same compile lines on any host: NVIDIA's make derives the OS from uname, and on Darwin it adds no OS define at all, so
# nvUnixVersion.h (NV_VERSION_STRING) refuses to build. TARGET_OS=Linux selects the RM's unix kernel interface, the one
# the XNU layer implements (D-K16 in 2508c38b:docs/historico/diseno/K0c-rm-macho.md); NVIDIA's tree is never modified.
mkdir -p "$O/mk"
MK=(make -n -B NV_VERBOSE=1 CC=__CC__ TARGET_OS=Linux TARGET_ARCH=x86_64 OUTPUTDIR="$O/mk")
"${MK[@]}" 2>/dev/null | grep -E '^__CC__ .* -c [^ ]+\.c ' > "$O/compile-lines.txt"
# g_nvid_string.c is generated into the isolated output tree, never into the pinned OGKM checkout.
nvid=$O/mk/g_nvid_string.c
if [ ! -f "$nvid" ]; then
  v=$(sed -n 's/^NVIDIA_VERSION *= *//p' "$T/version.mk")
  mkdir -p "$(dirname "$nvid")"
  printf 'const char NVRM_ID[] = "nvidia id: NVIDIA UNIX Open Kernel Module for x86_64  %s  Release Build  (k0c)";\nconst char *const pNVRM_ID = NVRM_ID + 11;\n' "$v" > "$nvid"
fi
echo "K0C sources $(wc -l < "$O/compile-lines.txt")"
mkdir -p "$O/obj"
# Fixes to NVIDIA's RM (patches/*.patch): each patched unit is compiled from a copy in the output; a patch that does not
# apply stops the build. patches.sha lets kernel/k1/build_kext.sh rebuild the objects when a patch changes.
rm -rf "$O/patched"; mkdir -p "$O/patched"
for p in "$PATCHES"/*.patch; do
  for f in $(sed -n 's/^+++ b\/\([^[:space:]]*\).*/\1/p' "$p"); do
    mkdir -p "$O/patched/$(dirname "$f")"; [ -f "$O/patched/$f" ] || cp "$T/$f" "$O/patched/$f"
  done
  patch -s -p1 -d "$O/patched" < "$p" || { echo "K0C: $p does not apply"; exit 1; }
done
cat "$PATCHES"/*.patch | cksum > "$O/patches.sha"
i=0
while IFS= read -r line; do
  src=$(echo "$line" | sed -E 's/.* -c ([^ ]+\.c) .*/\1/')
  flags=$(echo "$line" | sed -E 's/^__CC__ //; s/ -c [^ ]+\.c .*//' \
    | sed -E 's/ -mcmodel=kernel//; s/ -mindirect-branch=[^ ]+//; s/ -mindirect-branch-register//; s/ -fcf-protection=[^ ]+//; s/ -mno-3dnow//')
  obj=$O/obj/$(echo "$src" | sed 's/^\.\.\//common_/' | tr '/' '_' | sed 's/\.c$/.o/')
  if [ -f "$O/patched/src/nvidia/$src" ]; then flags="$flags -iquote $R/$(dirname "$src")"; src=$O/patched/src/nvidia/$src; fi
  printf '%s\0%s\0%s\0' "$flags" "$src" "$obj"
  i=$((i+1))
done < "$O/compile-lines.txt" > "$O/jobs.bin"
export O; export CCS="${NVG_CCACHE:+$NVG_CCACHE }${CC[*]}"   # NVG_CCACHE: ccache's path, to reuse objects
xargs -0 -n3 -P "$J" sh -c 'eval "$CCS -mkernel -DNV_UNIX $0 -Wno-unused-command-line-argument -c $1 -o $2" 2>>"$O/errors.log" || echo "$1" >> "$O/failed.txt"' < "$O/jobs.bin"
fail=$( [ -f "$O/failed.txt" ] && wc -l < "$O/failed.txt" || echo 0 )
echo "K0C compiled $(ls "$O/obj" | wc -l) failed $fail"
if [ ${#LDR[@]} -gt 0 ]; then
  "${LDR[@]}" -o "$O/nv-kernel-macho.o" "$O"/obj/*.o
  "${NM[@]}" -u "$O/nv-kernel-macho.o" | sed 's/^ *U //; s/^_//' | sort -u > "$O/undefined.txt"
  "${NM[@]}" --defined-only -g "$O/nv-kernel-macho.o" | awk '{print $NF}' | sed 's/^_//' | sort -u > "$O/defined.txt"
else
  for f in "$O"/obj/*.o; do "${NM[@]}" -u "$f"; done | awk '{print $NF}' | sed 's/^_//' | sort -u > "$O/undefined-all.txt"
  for f in "$O"/obj/*.o; do "${NM[@]}" --defined-only -g "$f"; done | awk '{print $NF}' | sed 's/^_//' | sort -u > "$O/defined.txt"
  comm -23 "$O/undefined-all.txt" "$O/defined.txt" > "$O/undefined.txt"
fi
echo "K0C undefined $(wc -l < "$O/undefined.txt")"
