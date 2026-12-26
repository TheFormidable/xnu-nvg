#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
# NVGDisplay D1: compile the display layer (NVIDIA side with the NVKMS core's own flags, those of src/nvkms.c; XNU
# side against Kernel.framework on a Mac), then report which of the core's undefined symbols (D0) the layer defines,
# which are still missing, and what the layer itself needs from NVGRM and the kernel. Compilation only: nothing is
# linked into a kext, nothing is loaded.
# usage: build_display.sh <ogkm-tree> <d0-out> <out>
set -euo pipefail
T=$(cd "$1" && pwd); D=$(cd "$2" && pwd); mkdir -p "$3"; O=$(cd "$3" && pwd)
X=$(cd "$(dirname "$0")" && pwd); K=$(cd "$X/../../xnu" && pwd)
if [ "$(uname -s)" = Darwin ]; then CC=(xcrun clang -arch x86_64 -mmacosx-version-min=13.0); NM=(xcrun nm)
else CC=(clang -target x86_64-apple-macos13); NM=(llvm-nm); fi
DROP='s/ -mcmodel=kernel//; s/ -mindirect-branch=[^ ]+//; s/ -mindirect-branch-register//; s/ -mfunction-return=[^ ]+//; s/ -fcf-protection=[^ ]+//; s/ -mno-3dnow//; s/ -MMD -MF [^ ]+ -MP -MT [^ ]+//'
FL=$(grep -F ' -c src/nvkms.c ' "$D/compile-lines.txt" | head -1 | sed -E 's/^__CC__ //; s/ -c [^ ]+\.c .*//' | sed -E "$DROP")
rm -rf "$O/obj" "$O/failed.txt"; mkdir -p "$O/obj"; : > "$O/errors.log"
cd "$T/src/nvidia-modeset"
n=0; fail=0
for f in "$X"/src/*.c; do
  b=$(basename "$f" .c)
  if eval "${CC[*]} -mkernel $FL -I $T -I $X/include -I $X/src -I $K/include -Wall -Wno-unused-command-line-argument -Werror -c $f -o $O/obj/$b.o" 2>>"$O/errors.log"
  then n=$((n+1)); else fail=$((fail+1)); echo "$f" >> "$O/failed.txt"; fi
done
if [ "$(uname -s)" = Darwin ]; then  # the XNU side only compiles against Kernel.framework (D-K17)
  KH="$(xcrun --show-sdk-path)/System/Library/Frameworks/Kernel.framework/Headers"
  if xcrun clang -arch x86_64 -mmacosx-version-min=13.0 -mkernel -DKERNEL -isystem "$KH" -I "$X/include" -Wall -Werror \
       -c "$X/kpi/nvgd_kpi_xnu.c" -o "$O/obj/nvgd_kpi_xnu.o" 2>>"$O/errors.log"
  then n=$((n+1)); else fail=$((fail+1)); echo "$X/kpi/nvgd_kpi_xnu.c" >> "$O/failed.txt"; fi
  if xcrun clang++ -arch x86_64 -mmacosx-version-min=13.0 -mkernel -std=gnu++17 -fno-rtti -fno-exceptions \
       -fapple-kext -DKERNEL -isystem "$KH" -I "$X/include" -Wall -Werror \
       -c "$X/kpi/nvgd_service.cpp" -o "$O/obj/nvgd_service.o" 2>>"$O/errors.log"
  then n=$((n+1)); else fail=$((fail+1)); echo "$X/kpi/nvgd_service.cpp" >> "$O/failed.txt"; fi
fi
echo "D1 layer compiled $n failed $fail"
for o in "$O"/obj/*.o; do "${NM[@]}" --defined-only -g "$o"; done | awk '{print $NF}' | sed 's/^_//' | sort -u > "$O/layer-defined.txt"
for o in "$O"/obj/*.o; do "${NM[@]}" -u "$o"; done | awk '{print $NF}' | sed 's/^_//' | sort -u > "$O/layer-undefined.txt"
comm -23 "$D/undefined.txt" "$O/layer-defined.txt" > "$O/core-still-undefined.txt"
# what the layer needs from outside NVGDisplay: not defined by the layer nor by the NVKMS core
comm -23 "$O/layer-undefined.txt" "$O/layer-defined.txt" | comm -23 - "$D/defined.txt" > "$O/layer-needs.txt"
echo "D1 core still undefined $(wc -l < "$O/core-still-undefined.txt"): $(tr '\n' ' ' < "$O/core-still-undefined.txt")"
echo "D1 layer needs $(wc -l < "$O/layer-needs.txt") symbols from NVGRM and the kernel"
