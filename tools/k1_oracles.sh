#!/bin/bash
# tools/k1_oracles.sh [SECONDS]: the two oracle rounds the parity thread wrote for what NVGMetal cannot do yet, in one go, on the
# Mac with the in-process ICD (no sudo, no kexts, no reboot; the same kind of run as pb41-pb46 with the air2nvvm hook):
#   pb47 --texel  texture_buffer_offsets: set 0 with texel-buffer bands (256+n, 320+n) and with mutable descriptors (32+n, 480+n),
#                 compute and vertex+fragment, plus an ordinary texture on the mutable layout (tm_x)
#   pb48 --tess   tessellation_quad: quad and triangle tessellated pipelines (vertex, control, evaluation, fragment) on the
#                 graphics layout with the tessellation stages; every stage's binary (NVuc) is exported
# Output: research/nvvm_graphics/pb/runs/pb47-<date>, pb48-<date> (the oracle's probe.log, exports, hook dumps) and
# k1-results/oracles-<date>/pb4{7,8}.tar.xz to commit and push. Needs the Mac's s145/ scripts and vendor-local/Vulkan-Headers as pb41 did.
set -u
X=$(cd "$(dirname "$0")/.." && pwd)
S=${1:-90}
T=$(date +%Y%m%d-%H%M%S)
D=$X/k1-results/oracles-$T; mkdir -p "$D" || exit 2
rc=0
for r in "pb47 --texel" "pb48 --tess"; do
  set -- $r; n=$1; f=$2
  echo "== $n $f"
  bash "$X/research/nvvm_graphics/pb/pb-oracle-run.sh" "$n-$T" "$S" "$f" 2>&1 | tail -40 | tee "$D/$n.out"
  run=$X/research/nvvm_graphics/pb/runs/$n-$T
  [ -d "$run" ] && tar -C "$run" -cJf "$D/$n.tar.xz" . || { echo "k1_oracles.sh: no run dir for $n"; rc=1; }
done
grep -h -E '^ORACLE (PASS|FAIL|tb_|tm_|tq_|tt_|layout|probe)' "$X"/research/nvvm_graphics/pb/runs/pb4[78]-$T/o1/probe.log 2>/dev/null | cut -c1-160
ls -la "$D"; echo "$D"
exit $rc
