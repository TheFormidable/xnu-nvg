#!/bin/bash
# tools/k1_oracles.sh [SECONDS]: the two oracle rounds the parity thread wrote for what NVGMetal cannot do yet, in one go, on the
# Mac with the in-process ICD (no sudo, no kexts, no reboot; the same kind of run as pb41-pb46 with the air2nvvm hook):
#   pb47 --texel  texture_buffer_offsets: set 0 with texel-buffer bands (256+n, 320+n) and with mutable descriptors (32+n, 480+n),
#                 compute and vertex+fragment, plus an ordinary texture on the mutable layout (tm_x)
#   pb48 --tess   tessellation_quad: 20 tessellated pipelines (vertex, control, evaluation, fragment) on the graphics layout with
#                 the tessellation stages: quad/triangle/isoline, three spacings, winding, point mode, per-patch and extra
#                 per-control-point outputs, control points out; every stage's binary (NVuc) is exported
#   pb49 --atomics  threadgroup atomics: 52 compute shaders, one atomic each (add, min/max s/u, and, or, xor, xchg, cas; buffer and
#                 shared; result used and ignored); tools/atomic_ops.py decodes the op words from the dumps
#   pb50 --widened, --widened-tess   the same graphics oracle (pb41) and tessellated pipelines on the device's own widened layout
#                 (NVG_TESSELLATION=1): the rules of every model for the fingerprint tessellation will use, and the resource variants
# Output: research/nvvm_graphics/pb/runs/pb47..pb51-<date> (the oracle's probe.log, exports, hook dumps) and
# k1-results/oracles-<date>/pb4{7,8,9}/pb5{0,1}.tar.xz to commit and push. Needs the Mac's s145/ scripts and vendor-local/Vulkan-Headers as pb41 did.
set -u
X=$(cd "$(dirname "$0")/.." && pwd)
S=${1:-300}   # pb48/pb51 make 20 / 24 tessellated pipelines
T=$(date +%Y%m%d-%H%M%S)
D=$X/k1-results/oracles-$T; mkdir -p "$D" || exit 2
rc=0
# pb47 (texel layouts) already ran on 11-dic 17:37 and its answer is in the rules; PB47=1 repeats it
# pb48 (tessellated states) and pb49 (atomics) ran on 11-dic 22:45 and are decoded: PB48=1 / PB49=1 repeat them
runs=("pb50 --widened" "pb51 --widened-tess"); [ "${PB49:-0}" = 1 ] && runs=("pb49 --atomics" "${runs[@]}"); [ "${PB48:-0}" = 1 ] && runs=("pb48 --tess" "${runs[@]}")
[ "${PB47:-0}" = 1 ] && runs=("pb47 --texel" "${runs[@]}")
for r in "${runs[@]}"; do
  set -- $r; n=$1; f=$2
  echo "== $n $f"
  bash "$X/research/nvvm_graphics/pb/pb-oracle-run.sh" "$n-$T" "$S" "$f" 2>&1 | tail -40 | tee "$D/$n.out"
  run=$X/research/nvvm_graphics/pb/runs/$n-$T
  [ -d "$run" ] && tar -C "$run" -cJf "$D/$n.tar.xz" . || { echo "k1_oracles.sh: no run dir for $n"; rc=1; }
done
grep -h -E '^ORACLE (PASS|FAIL|tb_|tm_|tq_|tt_|ti_|layout|probe)' "$X"/research/nvvm_graphics/pb/runs/pb4[789]-$T/o1/probe.log "$X"/research/nvvm_graphics/pb/runs/pb5[01]-$T/o1/probe.log 2>/dev/null | cut -c1-160
ls -la "$D"; echo "$D"
exit $rc
