#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# NVGDisplay D0: compile NVIDIA's OS-independent NVKMS core (src/nvidia-modeset of open-gpu-kernel-modules,
# unmodified: nv-modeset-kernel.o on Linux) as Mach-O kernel objects for x86_64 macOS, and list what is still
# undefined: the exact set of symbols the XNU integration layer has to provide. Compiles only: nothing is linked
# into a kext, nothing is loaded.
#
#   kernel/display/d0/build_nvkms_macho.sh OGKM_TREE OUT_DIR [JOBS]
#
# Same method as kernel/k0c/build_rm_macho.sh (D-K16): NVIDIA's own compile lines (make -n, TARGET_OS=Linux so the
# defines match the RM we link against), every define and include kept, only the toolchain swapped:
#   - clang/clang++ for x86_64-apple-macos with -mkernel; C++ also gets -fapple-kext (libkern C++ ABI)
#   - drops GCC/Linux-only flags: -mcmodel=kernel, retpoline thunks, -fcf-protection, -mindirect-branch-register,
#     -mfunction-return=thunk-extern, -mno-3dnow
#   - the five compressed shader blobs (ld --format=binary on Linux) become one .incbin assembly unit each, with the
#     same _binary_<arch>_shaders_xz_{start,end} symbols nvidia-3d-init.c expects
set -euo pipefail
T=$(cd "${1:?OGKM_TREE}" && pwd); O=$(mkdir -p "${2:?OUT_DIR}" && cd "$2" && pwd); J=${3:-$(getconf _NPROCESSORS_ONLN)}
M=$T/src/nvidia-modeset
if [ "$(uname -s)" = Darwin ]; then
  CC=(xcrun clang -arch x86_64 -mmacosx-version-min=13.0); CXX=(xcrun clang++ -arch x86_64 -mmacosx-version-min=13.0)
  NM=(xcrun nm); LDR=(xcrun ld -r -arch x86_64)
else
  CC=(clang -target x86_64-apple-macos13); CXX=(clang++ -target x86_64-apple-macos13); NM=(llvm-nm); LDR=()
fi
PATCH=$(cd "$(dirname "$0")/../patches" && pwd)/615-viewport-scaling.patch
cd "$M"
# OUTPUTDIR outside NVIDIA's tree: make -n still runs the Makefile's $(shell) probes, which create OUTPUTDIR. Nothing
# is written inside OGKM_TREE, so a tree shared between builds stays pristine.
mkdir -p "$O/mk"
MK=(make -n -B NV_VERBOSE=1 CC=__CC__ CXX=__CXX__ TARGET_OS=Linux TARGET_ARCH=x86_64 OUTPUTDIR="$O/mk")
"${MK[@]}" 2>/dev/null | grep -E '^__(CC|CXX)__ .* -c [^ ]+\.(c|cpp) ' > "$O/compile-lines.txt"
# g_nvid_string.c is written by make itself, not by a compile line; its compile line reads it from OUTPUTDIR
v=$(sed -n 's/^NVIDIA_VERSION *= *//p' "$T/version.mk")
printf 'const char  NV_KMS_ID[] = "nvidia id: NVIDIA UNIX Open Kernel Mode Setting Driver for x86_64  %s  Release Build  (nvgdisplay-d0)";\nconst char *const pNV_KMS_ID =  NV_KMS_ID + 11;\n' "$v" > "$O/mk/g_nvid_string.c"
echo "D0 sources $(wc -l < "$O/compile-lines.txt")"
# HiDPI (F7): the one patched unit is compiled from a patched copy in the output; OGKM_TREE stays pristine. The patch
# only acts when the primary layer's source and destination sizes differ (NVGFramebuffer: nvgfbhidpi=1).
rm -rf "$O/patched"; mkdir -p "$O/patched/kapi/src"
cp "$M/kapi/src/nvkms-kapi.c" "$O/patched/kapi/src/"
patch -s -p1 -d "$O/patched" < "$PATCH" || { echo "D0: $PATCH does not apply"; exit 1; }
grep -q '^__CC__ .* -c kapi/src/nvkms-kapi\.c ' "$O/compile-lines.txt" || { echo "D0: nvkms-kapi.c is not in the build"; exit 1; }
DROP='s/ -mcmodel=kernel//; s/ -mindirect-branch=[^ ]+//; s/ -mindirect-branch-register//; s/ -mfunction-return=[^ ]+//; s/ -fcf-protection=[^ ]+//; s/ -mno-3dnow//; s/ -MMD -MF [^ ]+ -MP -MT [^ ]+//'
rm -rf "$O/obj" "$O/failed.txt"; mkdir -p "$O/obj"; : > "$O/errors.log"
while IFS= read -r line; do
  kind=C; case "$line" in __CXX__*) kind=CXX;; esac
  src=$(echo "$line" | sed -E 's/.* -c ([^ ]+\.(c|cpp)) .*/\1/')
  flags=$(echo "$line" | sed -E 's/^__(CC|CXX)__ //; s/ -c [^ ]+\.(c|cpp) .*//' | sed -E "$DROP")
  obj=$O/obj/$(echo "$src" | sed 's/^\.\.\//common_/' | tr '/' '_' | sed -E 's/\.(c|cpp)$/.o/')
  if [ "$src" = kapi/src/nvkms-kapi.c ]; then src=$O/patched/$src; flags="$flags -iquote $M/kapi/src"; fi
  printf '%s\0%s\0%s\0%s\0' "$kind" "$flags" "$src" "$obj"
done < "$O/compile-lines.txt" > "$O/jobs.bin"
export O; export CCS="${CC[*]}"; export CXXS="${CXX[*]}"
xargs -0 -n4 -P "$J" sh -c '
  if [ "$0" = CXX ]; then C="$CXXS -fapple-kext"; else C="$CCS"; fi
  eval "$C -mkernel $1 -Wno-unused-command-line-argument -c $2 -o $3" 2>>"$O/errors.log" || echo "$2" >> "$O/failed.txt"' < "$O/jobs.bin"
# Shader blobs: xz -C none exactly as NVIDIA's rule, embedded read-only in __TEXT,__const
for a in turing ampere hopper blackwell gb20x; do
  xz -ce -C none < src/shaders/g_${a}_shaders > "$O/${a}_shaders.xz"
  printf '\t.section __TEXT,__const\n\t.globl __binary_%s_shaders_xz_start\n\t.globl __binary_%s_shaders_xz_end\n\t.p2align 4\n__binary_%s_shaders_xz_start:\n\t.incbin "%s"\n__binary_%s_shaders_xz_end:\n' \
    "$a" "$a" "$a" "$O/${a}_shaders.xz" "$a" > "$O/${a}_shaders.s"
  "${CC[@]}" -c "$O/${a}_shaders.s" -o "$O/obj/${a}_shaders.xz.o" 2>>"$O/errors.log" || echo "${a}_shaders.s" >> "$O/failed.txt"
done
fail=$( [ -f "$O/failed.txt" ] && wc -l < "$O/failed.txt" || echo 0 )
shasum -a 256 "$PATCH" | cut -d" " -f1 > "$O/patches.sha"
echo "D0 compiled $(ls "$O/obj" | wc -l) failed $fail"
if [ ${#LDR[@]} -gt 0 ]; then
  "${LDR[@]}" -o "$O/nv-modeset-kernel-macho.o" "$O"/obj/*.o
  "${NM[@]}" -u "$O/nv-modeset-kernel-macho.o" | sed 's/^ *U //; s/^_//' | sort -u > "$O/undefined.txt"
  "${NM[@]}" --defined-only -g "$O/nv-modeset-kernel-macho.o" | awk '{print $NF}' | sed 's/^_//' | sort -u > "$O/defined.txt"
else
  for f in "$O"/obj/*.o; do "${NM[@]}" -u "$f"; done | awk '{print $NF}' | sed 's/^_//' | sort -u > "$O/undefined-all.txt"
  for f in "$O"/obj/*.o; do "${NM[@]}" --defined-only -g "$f"; done | awk '{print $NF}' | sed 's/^_//' | sort -u > "$O/defined.txt"
  comm -23 "$O/undefined-all.txt" "$O/defined.txt" > "$O/undefined.txt"
fi
echo "D0 undefined $(wc -l < "$O/undefined.txt")"
