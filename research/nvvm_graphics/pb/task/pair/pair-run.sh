#!/bin/bash
# research/nvvm_graphics/pb/task/pair/pair-run.sh TAG : task_pair (which buffer the task stage reads when the mesh stage has a
# uniform buffer too) on the in-process ICD (build/libnvg_vulkan.dylib), one variant per process, under guard.sh. Results: pb/runs/TAG.
set -u
X=$(cd "$(dirname "$0")/../../../../.." && pwd)
P=$X/research/nvvm_graphics/pb
T=${1:?tag}; D=$P/runs/$T
[ -e "$D" ] && { echo "pair-run.sh: $D exists"; exit 2; }
ICD=$X/build/libnvg_vulkan.dylib; B=$X/build/task_pair
[ -f "$ICD" ] || { echo "pair-run.sh: no $ICD"; exit 2; }
xcrun --sdk macosx clang -arch x86_64 -std=c11 -O2 -Wall -Wextra -Werror -Wno-missing-field-initializers \
  -I"${NVG_VULKAN_INCLUDE:-$X/vendor-local/Vulkan-Headers/include}" "$P/task/pair/task_pair.c" -o "$B" || exit 2
. "$P/guard.sh"
mkdir -p "$D" || exit 2
{ echo "probe $(shasum -a256 "$B" | cut -c1-64)"; echo "icd $(shasum -a256 "$ICD" | cut -c1-64)"; } > "$D/env.txt"
guard_begin "$D/env.txt"
for v in dp-s3 dp-s3-B dp-s3-F dp-s3-H dp-s3-X dp-s3-V dp-s3-P dp-s3-BFHXVP dd-s3-BFHXVP pd-s3-BFHXVP; do
  ( cd "$D" && "$X/s145/run_to.sh" 30 "$B" "$ICD" $v > "$D/$v.log" 2>&1 ); echo "rc $v $?" >> "$D/env.txt"
  grep '^PAIR' "$D/$v.log"
  sleep 3
done
guard_end "$D/env.txt" || exit 10
