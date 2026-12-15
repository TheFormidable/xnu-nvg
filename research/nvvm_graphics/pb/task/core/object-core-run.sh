#!/bin/bash
# research/nvvm_graphics/pb/task/core/object-core-run.sh TAG : object_core (driver-compiled task + mesh on NVGMetal's object
# layout and render encoder) on the in-process ICD (build/libnvg_vulkan.dylib), const, table0, table, one per process, under
# guard.sh. Results: pb/runs/TAG.
set -u
X=$(cd "$(dirname "$0")/../../../../.." && pwd)
P=$X/research/nvvm_graphics/pb
T=${1:?tag}; D=$P/runs/$T
[ -e "$D" ] && { echo "object-core-run.sh: $D exists"; exit 2; }
ICD=$X/build/libnvg_vulkan.dylib; B=$X/build/object_core
[ -f "$ICD" ] || { echo "object-core-run.sh: no $ICD"; exit 2; }
"$P/task/core/build_object_core_macos.sh" || exit 2
export NVG_MESH=1
. "$P/guard.sh"
mkdir -p "$D" || exit 2
{ echo "probe $(shasum -a256 "$B" | cut -c1-64)"; echo "icd $(shasum -a256 "$ICD" | cut -c1-64)"; } > "$D/env.txt"
guard_begin "$D/env.txt"
for v in const table0 table; do
  ( cd "$D" && "$X/s145/run_to.sh" 30 "$B" "$ICD" $v > "$D/$v.log" 2>&1 ); echo "rc $v $?" >> "$D/env.txt"
  grep '^OBJCORE' "$D/$v.log" | grep -v device
  sleep 3
done
guard_end "$D/env.txt" || exit 10
