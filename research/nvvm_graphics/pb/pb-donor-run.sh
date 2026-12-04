#!/bin/bash
# research/nvvm_graphics/pb/pb-donor-run.sh [--like] TAG [SECONDS] [DONOR_KEYS] : pb19, S3 keys donated by the driver
# (native/inproc/nvg_s3_keys.c, P13). One process each, under the guard of guard.sh (exit 10 on any change):
#   d1  NVG_PB_DONOR=1: donate the three keys (trivial compute and vertex+fragment pipelines, CAPTURE_DATA, exported,
#       never run), write donor.keys; then m1 (s1's kernel) and m2 (z1's kernel, all air2nvvm, +200000) with the donor
#       compute key in place of their files' key (P8)
#   d2  NVG_PB_DONOR=2 with d1's donor.keys (another process): hp (the graphics pair) with the donor vertex and fragment
#       keys (P12)
#   d3  NVG_PB_DONOR=2 with d1's donor.keys: m2 then m1, the donor key read from the file
#   d4  NVG_PB_DONOR=1 again: are a second process's donated keys the same bytes as d1's (cmp)?
#   with LIKE=1 in the environment (pb20: pb19's keys of trivial pipelines were refused, COMPILE_REQUIRED, the key
#   follows the pipeline's create info), instead of d1-d4:
#   e0  control: m2 with its file key (x1's, pb18 PASS)
#   e1  NVG_PB_DONOR=3: before each P8, a key donated with that pipeline's own layout (nvg_s3_keys_donate_like); m1, m2
#   e2  NVG_PB_DONOR=3: P12 donates with hp's own graphics create info; hp
#   e3/e4  NVG_PB_DONOR=2 with e1's / e2's donor.keys (other processes): m2; hp
#   d5  (DONOR_KEYS given, e.g. a donor.keys of an earlier boot) NVG_PB_DONOR=2 with that file: m2 and hp
# Results: research/nvvm_graphics/pb/runs/TAG/{env.txt, dN/probe.log, dN/donor.keys}.
set -u
X=$(cd "$(dirname "$0")/../../.." && pwd)
P=$X/research/nvvm_graphics/pb
[ "${1:-}" = --like ] && { LIKE=1; shift; }   # --like: the pb20 cases (same as LIKE=1 in the environment)
T=${1:?tag}; S=${2:-60}; OLD=${3:-}
D=$P/runs/$T
[ -e "$D" ] && { echo "pb-donor-run.sh: $D exists"; exit 2; }
[ -n "$OLD" ] && [ ! -f "$OLD" ] && { echo "pb-donor-run.sh: no $OLD"; exit 2; }
bash "$P/build_macos.sh" || exit 2
. "$P/guard.sh"
B=$X/build/test_pipeline_binary; ICD=$X/build/libnvg_vulkan.dylib; BL=$P/payload/blobs
mkdir -p "$D" || exit 2
{ echo "probe $(shasum -a256 "$B" | cut -c1-64)"; echo "icd $(shasum -a256 "$ICD" | cut -c1-64)"
  for f in m1 m2 hp-0 hp-1; do echo "blob $f $(shasum -a256 "$BL/$f.bin" | cut -c1-64)"; done
  [ -n "$OLD" ] && echo "old keys $OLD $(shasum -a256 "$OLD" | cut -c1-64)"
  echo "uptime $(sysctl -n kern.boottime 2>/dev/null)"
  echo "commit $(git -C "$X" rev-parse HEAD) $(git -C "$X" status --short | wc -l | tr -d ' ') dirty"; } > "$D/env.txt"
guard_begin "$D/env.txt"
rc=0
one() {   # name, then env assignments
  local n=$1; shift
  mkdir -p "$D/$n"
  ( cd "$D/$n" && env __GL_SHADER_DISK_CACHE=0 "$@" "$X/s145/run_to.sh" "$S" "$B" "$ICD" > "$D/$n/probe.log" 2>&1 )
  local r=$?
  echo "== $n rc=$r"; grep -E '^(P13 |P8 (slot|pipeline|donate|like|[a-z0-9]+ dispatch)|P12 (slot|pipeline|draw|donate|like)|PB )' "$D/$n/probe.log" | cut -c1-200
  [ $r = 0 ] || rc=$r
  return $r
}
if [ "${LIKE:-0}" = 1 ]; then
  one e0 NVG_PB_INJ_IN="$BL/m2" NVG_PB_INJ_BIAS=200000
  [ $? != 3 ] && one e1 NVG_PB_DONOR=3 NVG_PB_INJ_IN="$BL/m1,$BL/m2" NVG_PB_INJ_BIAS=0,200000 NVG_PB_INJ_KERN=s1,inj
  [ $? != 3 ] && one e2 NVG_PB_DONOR=3 NVG_PB_GFX=2 NVG_PB_GFX_IN="$BL/hp"
  if [ $rc != 3 ] && [ -f "$D/e1/donor.keys" ]; then mkdir -p "$D/e3"; cp "$D/e1/donor.keys" "$D/e3/"
    one e3 NVG_PB_DONOR=2 NVG_PB_INJ_IN="$BL/m2" NVG_PB_INJ_BIAS=200000; fi
  if [ $rc != 3 ] && [ -f "$D/e2/donor.keys" ]; then mkdir -p "$D/e4"; cp "$D/e2/donor.keys" "$D/e4/"
    one e4 NVG_PB_DONOR=2 NVG_PB_GFX=2 NVG_PB_GFX_IN="$BL/hp"; fi
  guard_end "$D/env.txt"; g=$?
  echo "rc $rc" >> "$D/env.txt"
  [ $g = 10 ] && exit 10
  exit $rc
fi
one d1 NVG_PB_DONOR=1 NVG_PB_INJ_IN="$BL/m1,$BL/m2" NVG_PB_INJ_BIAS=0,200000 NVG_PB_INJ_KERN=s1,inj
r=$?
if [ $r != 3 ] && [ -f "$D/d1/donor.keys" ]; then
  mkdir -p "$D/d2" "$D/d3"; cp "$D/d1/donor.keys" "$D/d2/"; cp "$D/d1/donor.keys" "$D/d3/"
  one d2 NVG_PB_DONOR=2 NVG_PB_GFX=2 NVG_PB_GFX_IN="$BL/hp"
  [ $? != 3 ] && one d3 NVG_PB_DONOR=2 NVG_PB_INJ_IN="$BL/m2,$BL/m1" NVG_PB_INJ_BIAS=200000,0 NVG_PB_INJ_KERN=inj,s1
  [ $? != 3 ] && { one d4 NVG_PB_DONOR=1 NVG_PB_INJ_IN="$BL/m2" NVG_PB_INJ_BIAS=200000
                   cmp -s "$D/d1/donor.keys" "$D/d4/donor.keys" && echo "== d4 keys same as d1" || echo "== d4 keys differ from d1"; }
fi
if [ -n "$OLD" ] && [ $rc != 3 ]; then
  mkdir -p "$D/d5"; cp "$OLD" "$D/d5/donor.keys"
  one d5 NVG_PB_DONOR=2 NVG_PB_INJ_IN="$BL/m2" NVG_PB_INJ_BIAS=200000
  [ $? != 3 ] && { mkdir -p "$D/d5g"; cp "$OLD" "$D/d5g/donor.keys"; one d5g NVG_PB_DONOR=2 NVG_PB_GFX=2 NVG_PB_GFX_IN="$BL/hp"; }
fi
guard_end "$D/env.txt"; g=$?
echo "rc $rc" >> "$D/env.txt"
[ $g = 10 ] && exit 10
exit $rc
