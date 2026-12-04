#!/bin/bash
# research/nvvm_graphics/pb/pb-gfx-run.sh TAG [SECONDS] : pb12, graphics pipeline binaries. Process 1 (NVG_PB_GFX=1):
# P11, g.vert/g.frag into a 64x64 R32_UINT target from SPIR-V with CAPTURE_DATA, drawn and checked
# ((x + 64*y)*3 + 1), every binary exported as gfx-<i>.{key,bin}, then P12, the same pipeline from those files with no
# shader module, drawn and checked. Process 2 (NVG_PB_GFX=2): P12 alone from process 1's files, in a process that
# never compiled the shaders. Under the guard of guard.sh (exit 10 on any change). The exports go to the cloud, which
# reads the graphics blob format (how many binaries, NVuc per stage, state block) for nvg_s3_blob.
# Results: research/nvvm_graphics/pb/runs/TAG/{env.txt, probe1.log, probe2.log, gfx-<i>.key, gfx-<i>.bin}.
# TAG SECONDS name ... (pb13): process 2 alone for each payload/blobs/<name>-<i>.{key,bin}, logs probe-<name>.log.
set -u
X=$(cd "$(dirname "$0")/../../.." && pwd)
P=$X/research/nvvm_graphics/pb
T=${1:?tag}; S=${2:-60}; shift $(( $# < 2 ? $# : 2 )); NAMES=${*:-}
D=$P/runs/$T
[ -e "$D" ] && { echo "pb-gfx-run.sh: $D exists"; exit 2; }
bash "$P/build_macos.sh" || exit 2
. "$P/guard.sh"
B=$X/build/test_pipeline_binary; ICD=$X/build/libnvg_vulkan.dylib
mkdir -p "$D" || exit 2
{ echo "probe $(shasum -a256 "$B" | cut -c1-64)"; echo "icd $(shasum -a256 "$ICD" | cut -c1-64)"
  echo "commit $(git -C "$X" rev-parse HEAD) $(git -C "$X" status --short | wc -l | tr -d ' ') dirty"; } > "$D/env.txt"
guard_begin "$D/env.txt"
rc=0
if [ -n "$NAMES" ]; then
  for f in "$P"/payload/blobs/*.bin; do echo "blob $(basename "$f") $(shasum -a256 "$f" | cut -c1-64)"; done >> "$D/env.txt"
  for x in $NAMES; do
    ( cd "$D" && env __GL_SHADER_DISK_CACHE=0 NVG_PB_GFX=2 NVG_PB_GFX_IN="$P/payload/blobs/$x" "$X/s145/run_to.sh" "$S" "$B" "$ICD" > "$D/probe-$x.log" 2>&1 )
    r=$?
    echo "== $x rc=$r"; grep -E '^(P12 (pipeline|draw|binaries)|PB )' "$D/probe-$x.log" | cut -c1-200
    [ $r = 0 ] || rc=$r
    [ $r = 3 ] && break
  done
else
for m in 1 2; do
  ( cd "$D" && env __GL_SHADER_DISK_CACHE=0 NVG_PB_GFX=$m "$X/s145/run_to.sh" "$S" "$B" "$ICD" > "$D/probe$m.log" 2>&1 )
  r=$?
  echo "== process $m rc=$r"; grep -E '^(P0 features|P1[12] |PB )' "$D/probe$m.log" | cut -c1-200
  [ $r = 0 ] || rc=$r
  [ $r = 3 ] && break
  [ $m = 1 ] && ! ls "$D"/gfx-0.bin >/dev/null 2>&1 && break
done
fi
ls -l "$D"/gfx-* 2>/dev/null
guard_end "$D/env.txt"; g=$?
echo "rc $rc" >> "$D/env.txt"
[ $g = 10 ] && exit 10
exit $rc
