#!/bin/bash
# research/nvvm_graphics/pb/fsi/fsi-run.sh TAG [SECONDS] : S6 baseline, NVIDIA's own pixel-ordered interlock from SPIR-V
# (fsi_baseline.c) on the in-process ICD (build/libnvg_vulkan.dylib of this worktree), offscreen, under guard.sh.
# Results: research/nvvm_graphics/pb/runs/TAG/{env.txt, probe.log}.
set -u
X=$(cd "$(dirname "$0")/../../../.." && pwd)
P=$X/research/nvvm_graphics/pb
T=${1:?tag}; S=${2:-60}
D=$P/runs/$T
[ -e "$D" ] && { echo "fsi-run.sh: $D exists"; exit 2; }
[[ $(uname -s) == Darwin && $(uname -m) == x86_64 ]] || { echo "Intel macOS required" >&2; exit 2; }
ICD=$X/build/libnvg_vulkan.dylib; B=$X/build/fsi_baseline
[ -f "$ICD" ] || { echo "fsi-run.sh: no $ICD"; exit 2; }
xcrun --sdk macosx clang -arch x86_64 -std=c11 -O2 -Wall -Wextra -Werror -Wno-missing-field-initializers \
  -I"${NVG_VULKAN_INCLUDE:-$X/vendor-local/Vulkan-Headers/include}" "$P/fsi/fsi_baseline.c" -o "$B" || exit 2
. "$P/guard.sh"
mkdir -p "$D" || exit 2
{ echo "probe $(shasum -a256 "$B" | cut -c1-64)"; echo "icd $(shasum -a256 "$ICD" | cut -c1-64)"
  echo "commit $(git -C "$X" rev-parse HEAD) $(git -C "$X" status --short | wc -l | tr -d ' ') dirty"; } > "$D/env.txt"
guard_begin "$D/env.txt"
( cd "$D" && "$X/s145/run_to.sh" "$S" "$B" "$ICD" 8 4 > "$D/probe.log" 2>&1 ); rc=$?
( cd "$D" && "$X/s145/run_to.sh" "$S" "$B" "$ICD" 64 2 > "$D/probe64.log" 2>&1 ); rc2=$?
( cd "$D" && "$X/s145/run_to.sh" "$S" "$B" "$ICD" 8 4 vram > "$D/probevram.log" 2>&1 ); rc3=$?
echo "rc $rc rc64 $rc2 rcvram $rc3" >> "$D/env.txt"
grep '^FSI' "$D/probe.log"; grep '^FSI' "$D/probe64.log" | grep -v features; grep '^FSI' "$D/probevram.log" | grep 'sb memory\|buf_\|FSI [PF]'
guard_end "$D/env.txt" || exit 10
exit $rc
