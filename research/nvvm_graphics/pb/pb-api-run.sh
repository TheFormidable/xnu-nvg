#!/bin/bash
# research/nvvm_graphics/pb/pb-api-run.sh TAG [SECONDS] : pb26, native/inproc/nvg_s3_pipeline (what NVGMetal calls:
# NVuc in, VkPipeline out, keys donated and cached per shape) on the blobs pb18/pb25 ran. One process each (P15):
#   c1  m1 then m2 (s1's kernel, and z1's, all air2nvvm, +200000) as compute pipelines of one layout: 4096/4096 each,
#       and one donation for both
#   g1  a3 (pb25's AIR pair) as a graphics pipeline with the twin of a3.twin, twice: 4096/4096 each, one donation
# Under the guard of guard.sh. Results: research/nvvm_graphics/pb/runs/TAG/{env.txt, c1|g1/probe.log}.
set -u
X=$(cd "$(dirname "$0")/../../.." && pwd)
P=$X/research/nvvm_graphics/pb
T=${1:?tag}; S=${2:-60}
D=$P/runs/$T
[ -e "$D" ] && { echo "pb-api-run.sh: $D exists"; exit 2; }
bash "$P/build_macos.sh" || exit 2
. "$P/guard.sh"
B=$X/build/test_pipeline_binary; ICD=$X/build/libnvg_vulkan.dylib; BL=$P/payload/blobs
mkdir -p "$D/c1" "$D/g1" || exit 2
{ echo "probe $(shasum -a256 "$B" | cut -c1-64)"; echo "icd $(shasum -a256 "$ICD" | cut -c1-64)"
  for f in m1 m2 a3-0 a3-1; do echo "blob $f $(shasum -a256 "$BL/$f.bin" | cut -c1-64)"; done
  echo "commit $(git -C "$X" rev-parse HEAD) $(git -C "$X" status --short | wc -l | tr -d ' ') dirty"; } > "$D/env.txt"
guard_begin "$D/env.txt"
rc=0
( cd "$D/c1" && env __GL_SHADER_DISK_CACHE=0 NVG_PB_API=1 NVG_PB_INJ_IN="$BL/m1,$BL/m2" NVG_PB_INJ_BIAS=0,200000 NVG_PB_INJ_KERN=s1,inj \
    "$X/s145/run_to.sh" "$S" "$B" "$ICD" > "$D/c1/probe.log" 2>&1 )
r=$?; echo "== c1 rc=$r"; grep -E '^(P15 |P8 [a-z0-9]+ dispatch|PB )' "$D/c1/probe.log" | cut -c1-220
[ $r = 0 ] || rc=$r
if [ $r != 3 ]; then
  ( cd "$D/g1" && env __GL_SHADER_DISK_CACHE=0 NVG_PB_GFX=5 NVG_PB_GFX_SET=3 NVG_PB_GFX_IN="$BL/a3" NVG_PB_TWIN="$(cat "$BL/a3.twin")" \
      "$X/s145/run_to.sh" "$S" "$B" "$ICD" > "$D/g1/probe.log" 2>&1 )
  r=$?; echo "== g1 rc=$r"; grep -E '^(P15 |PB )' "$D/g1/probe.log" | cut -c1-220
  [ $r = 0 ] || rc=$r
fi
guard_end "$D/env.txt"; g=$?
echo "rc $rc" >> "$D/env.txt"
[ $g = 10 ] && exit 10
exit $rc
