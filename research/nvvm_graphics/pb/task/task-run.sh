#!/bin/bash
# research/nvvm_graphics/pb/task/task-run.sh TAG : task_baseline (the driver's own task + mesh pipelines from SPIR-V) on the
# in-process ICD (build/libnvg_vulkan.dylib of this worktree), one variant per process, under guard.sh. Results: pb/runs/TAG.
set -u
X=$(cd "$(dirname "$0")/../../../.." && pwd)
P=$X/research/nvvm_graphics/pb
T=${1:?tag}; D=$P/runs/$T
[ -e "$D" ] && { echo "task-run.sh: $D exists"; exit 2; }
ICD=$X/build/libnvg_vulkan.dylib; B=$X/build/task_baseline
[ -f "$ICD" ] || { echo "task-run.sh: no $ICD"; exit 2; }
xcrun --sdk macosx clang -arch x86_64 -std=c11 -O2 -Wall -Wextra -Werror -Wno-missing-field-initializers \
  -I"${NVG_VULKAN_INCLUDE:-$X/vendor-local/Vulkan-Headers/include}" "$P/task/task_baseline.c" -o "$B" || exit 2
. "$P/guard.sh"
mkdir -p "$D" || exit 2
{ echo "probe $(shasum -a256 "$B" | cut -c1-64)"; echo "icd $(shasum -a256 "$ICD" | cut -c1-64)"; } > "$D/env.txt"
guard_begin "$D/env.txt"
if [ -n "${2:-}" ]; then   # task-run.sh TAG export|import DIR...: the binaries experiment (ronda 38-39), variant ubodyn
  V=ubodyn; M=$2; case $M in import-*) V=${M#import-}; M=import;; swap-*) V=$M; M=swap;; esac
  for dd in "${@:3}"; do
    [ "$M" = swap ] || mkdir -p "$dd"; n=$(basename "$dd")
    ( cd "$D" && "$X/s145/run_to.sh" 30 "$B" "$ICD" $V $M "$dd" > "$D/$2-$n.log" 2>&1 ); echo "rc $2 $n $?" >> "$D/env.txt"
    echo "$2 $n: $(grep '^TASK' "$D/$2-$n.log" | grep -v device= | tr '\n' ' ')"
    sleep 3
  done
  guard_end "$D/env.txt" || exit 10; exit 0
fi
for v in const ubo ubodyn ssbo bda; do
  ( cd "$D" && "$X/s145/run_to.sh" 30 "$B" "$ICD" $v > "$D/$v.log" 2>&1 ); echo "rc $v $?" >> "$D/env.txt"
  grep '^TASK' "$D/$v.log" | grep -v device=
  sleep 3
done
guard_end "$D/env.txt" || exit 10
