#!/bin/bash
# research/nvvm_graphics/pb/pb-states-run.sh TAG [SECONDS] : pb8, the probe's P9 alone (NVG_PB_P9=1): s1-s4.comp
# (threadgroup memory of 256 B and 16 KiB, a subgroup broadcast, local size 8x4x2) from SPIR-V with CAPTURE_DATA,
# each dispatched, checked and exported as <name>-0.{key,bin}, under the guard of guard.sh (exit 10 on any change).
# The exports go to the cloud, which reads which state words follow threadgroup memory, subgroups and local size
# (nvg_s3_state_compute must reproduce them before the builder takes such kernels).
# Results: research/nvvm_graphics/pb/runs/TAG/{env.txt, probe.log, s1-0.bin ... s4-0.key}.
set -u
X=$(cd "$(dirname "$0")/../../.." && pwd)
P=$X/research/nvvm_graphics/pb
T=${1:?tag}; S=${2:-60}
D=$P/runs/$T
[ -e "$D" ] && { echo "pb-states-run.sh: $D exists"; exit 2; }
bash "$P/build_macos.sh" || exit 2
. "$P/guard.sh"
B=$X/build/test_pipeline_binary; ICD=$X/build/libnvg_vulkan.dylib
mkdir -p "$D" || exit 2
{ echo "probe $(shasum -a256 "$B" | cut -c1-64)"; echo "icd $(shasum -a256 "$ICD" | cut -c1-64)"
  echo "commit $(git -C "$X" rev-parse HEAD) $(git -C "$X" status --short | wc -l | tr -d ' ') dirty"; } > "$D/env.txt"
guard_begin "$D/env.txt"
( cd "$D" && env __GL_SHADER_DISK_CACHE=0 NVG_PB_P9=1 "$X/s145/run_to.sh" "$S" "$B" "$ICD" > "$D/probe.log" 2>&1 )
rc=$?
grep -E '^(P0 features|P9 .*(created|dispatch|binary key)|PB )' "$D/probe.log" | cut -c1-200
ls -l "$D"/*-0.bin 2>/dev/null
guard_end "$D/env.txt"; g=$?
echo "rc $rc" >> "$D/env.txt"
[ $g = 10 ] && exit 10
exit $rc
