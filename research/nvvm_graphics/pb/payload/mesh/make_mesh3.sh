#!/bin/bash
# pb37 GLVCs: Metal object functions (NVIDIA's task stage) and the mesh functions that read their payload, from Apple's
# AIR of fixtures/metal-src/meshobj.metal through air2nvvm --glvc (no SPIR-V, no driver GLVC). The hook substitutes them
# in pb35's task pipeline (g.task + gmt.mesh + g.frag):
#   to   objectMain      (meshobj.air)      for g.task: thread 0 writes the payload {tg.x, 7} and sets a 1x1x1 grid
#   mpl  meshPayload     (meshobj.air)      for gmt.mesh: the triangle moved by the payload's base word (0)
#   tc   objectChk       (meshobj_chk.ll)   for g.task: the same from thread 1
#   mpc  meshPayloadChk  (meshobj_chk.ll)   for gmt.mesh: moved by base + other - 7, 0 only when both words arrive
# usage: make_mesh3.sh <air2nvvm> [<probe_stages> <NVIDIA lib dir>]   (with the last two, also a CPU compile as a check)
set -euo pipefail
cd "$(dirname "$0")"
A=$1; P=${2:-}; L=${3:-}; G=../../..; F=$G/air2nvvm/fixtures/metal-src; t=$(mktemp -d); trap 'rm -rf "$t"' EXIT
o="--templates $G/air2nvvm/templates --dp-templates $G/interpose/dp-templates --opt 2"
for s in to:objectMain:meshobj.air:2 mpl:meshPayload:meshobj.air:4 tc:objectChk:meshobj_chk.ll:2 mpc:meshPayloadChk:meshobj_chk.ll:4; do
  IFS=: read -r n e src ls <<< "$s"
  "$A" "$F/$src" --entry "$e" --local-size "$ls,1,1" -o "$t/$n.bc" --glvc $n.glvc $o
  [ -n "$P" ] && NOTRACE=1 STAGES=reload,compile GLVCIN=$n.glvc UCOUT="$t/$n.nvuc" "$P" "$L" 3 | tail -1
done
sha256sum to.glvc mpl.glvc tc.glvc mpc.glvc | cut -c1-16
