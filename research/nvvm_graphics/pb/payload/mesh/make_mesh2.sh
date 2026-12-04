#!/bin/bash
# pb36 GLVCs: Apple's AIR of fixtures/metal-src/meshobj.metal (meshobj.air) through air2nvvm --glvc, no SPIR-V and no
# GLVC of the driver (dp/cgopts from the device templates). The hook substitutes them in pb35's pipelines:
#   mc  meshClip   in place of gmc.mesh (clip distances 1 and 2 + t: slots 8, 9)
#   mp  meshPrim   in place of gmp.mesh (primitive id and user(pk) at location 1, per primitive: 0 and 0)
#   fp  fragPrim   in place of gp.frag  ((x + 64*y)*3 + 1 + primitive_id + pk)
# usage: make_mesh2.sh <air2nvvm> [<probe_stages> <NVIDIA lib dir>]   (with the last two, also a CPU compile as a check)
set -euo pipefail
cd "$(dirname "$0")"
A=$1; P=${2:-}; L=${3:-}; G=../../..; t=$(mktemp -d); trap 'rm -rf "$t"' EXIT
o="--templates $G/air2nvvm/templates --dp-templates $G/interpose/dp-templates --opt 2"
for s in mc:meshClip mp:meshPrim fp:fragPrim; do
  n=${s%%:*}; e=${s#*:}
  "$A" $G/air2nvvm/fixtures/metal-src/meshobj.air --entry "$e" --local-size 4,1,1 --link 'user(pk)=1' -o "$t/$n.bc" --glvc $n.glvc $o
  [ -n "$P" ] && NOTRACE=1 STAGES=reload,compile GLVCIN=$n.glvc UCOUT="$t/$n.nvuc" "$P" "$L" 3 | tail -1
done
sha256sum mc.glvc mp.glvc fp.glvc | cut -c1-16
