#!/bin/bash
# research/nvvm_graphics/pb/pb-gkey-run.sh TAG [SECONDS] : pb21, which keys a graphics pipeline binary takes. pb20: a
# compute binary takes a key donated with its own layout, but hp (the graphics pair) refuses the donor keys even with
# its own create info (COMPILE_REQUIRED), while the stage keys come out the same. One process each (P14, NVG_PB_GFX=4):
# the keys of P11's create info with the shaders named (gv/gf: hp's own g.vert/g.frag; gv2/gf2: same interface, other
# code; dv/df: nvg_s3_keys' donors), never run, then hp's binaries with those keys, drawn and checked (hp's words).
#   h0 gv,gf (control: should be hp's own keys)   h1 gv,gf2   h2 gv2,gf   h3 gv,df   h4 dv,gf
#   h5 dv,df vertex key only (NVG_PB_DONOR_SLOTS=1)   h6 dv,df fragment key only (=2)
# Under the guard of guard.sh. Results: research/nvvm_graphics/pb/runs/TAG/{env.txt, hN/probe.log}.
set -u
X=$(cd "$(dirname "$0")/../../.." && pwd)
P=$X/research/nvvm_graphics/pb
T=${1:?tag}; S=${2:-60}
D=$P/runs/$T
[ -e "$D" ] && { echo "pb-gkey-run.sh: $D exists"; exit 2; }
bash "$P/build_macos.sh" || exit 2
. "$P/guard.sh"
B=$X/build/test_pipeline_binary; ICD=$X/build/libnvg_vulkan.dylib; BL=$P/payload/blobs
mkdir -p "$D" || exit 2
{ echo "probe $(shasum -a256 "$B" | cut -c1-64)"; echo "icd $(shasum -a256 "$ICD" | cut -c1-64)"
  for f in hp-0 hp-1; do echo "blob $f $(shasum -a256 "$BL/$f.bin" | cut -c1-64) key $(od -An -tx1 -v "$BL/$f.key" | tr -d ' \n')"; done
  echo "commit $(git -C "$X" rev-parse HEAD) $(git -C "$X" status --short | wc -l | tr -d ' ') dirty"; } > "$D/env.txt"
guard_begin "$D/env.txt"
rc=0
for spec in h0:gv,gf:3 h1:gv,gf2:3 h2:gv2,gf:3 h3:gv,df:3 h4:dv,gf:3 h5:dv,df:1 h6:dv,df:2; do
  n=${spec%%:*}; rest=${spec#*:}; gk=${rest%%:*}; sl=${rest#*:}
  mkdir -p "$D/$n"
  ( cd "$D/$n" && env __GL_SHADER_DISK_CACHE=0 NVG_PB_GFX=4 NVG_PB_GKEY=$gk NVG_PB_DONOR_SLOTS=$sl NVG_PB_GFX_IN="$BL/hp" \
      "$X/s145/run_to.sh" "$S" "$B" "$ICD" > "$D/$n/probe.log" 2>&1 )
  r=$?
  echo "== $n $gk slots=$sl rc=$r"; grep -E '^(P14 |P12 (slot|pipeline|draw)|PB )' "$D/$n/probe.log" | cut -c1-200
  [ $r = 0 ] || rc=$r
  [ $r = 3 ] && break
done
guard_end "$D/env.txt"; g=$?
echo "rc $rc" >> "$D/env.txt"
[ $g = 10 ] && exit 10
exit $rc
