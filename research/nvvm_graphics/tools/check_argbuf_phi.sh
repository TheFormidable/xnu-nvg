#!/bin/sh
# air2nvvm on the heap path: a texture and its sampler loaded from the same argument-buffer field in both arms of an
# if/else and sampled (and sized) after the join take a phi of the two loads. That shape refused "sample not bound to a
# [[texture]]/[[sampler]]" (No Man's Sky materials, nms27 19-dic: 2551 nil pipelines). fixtures/metal-src/argbuf_phi.air
# is an own reproducer (Apple's metal -O2). Cloud only; no NVIDIA library.
# usage: check_argbuf_phi.sh <air2nvvm command>
set -eu
A=$1
here=$(cd "$(dirname "$0")" && pwd); R=$(cd "$here/.." && pwd)
t=$(mktemp -d); trap 'rm -rf "$t"' EXIT
"$A" "$R/air2nvvm/fixtures/metal-src/argbuf_phi.air" --entry argbuf_phi -o "$t/ap.bc" --reflect "$t/ap.json" --link-auto --fc-default --heap-index raw
[ -s "$t/ap.bc" ] || { echo "FAIL: no output"; exit 1; }
# the same phi whose only users are size queries (argbuf_phi2.metal, the 3 PARTIAL of nms27 with constants "ones")
"$A" "$R/air2nvvm/fixtures/metal-src/argbuf_phi2.air" --entry argbuf_phi_query -o "$t/aq.bc" --reflect "$t/aq.json" --link-auto --fc-default --heap-index raw
[ -s "$t/aq.bc" ] || { echo "FAIL: no output (query)"; exit 1; }
echo "PASS argbuf_phi"
