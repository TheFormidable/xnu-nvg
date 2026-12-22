#!/bin/bash
# pb31 GLVCs: Metal mesh functions through air2nvvm with no GLVC of the driver: air2glvc.py on the mesh template
# (air2nvvm/templates/mesh, NVIDIA's CPU lowering of pb30's g.mesh), dp and cgopts from the device template of pb30's
# capture (interpose/dp-templates/model-5268: the driver presents a mesh stage to NVVM as ExecutionModelMeshNV). The hook
# substitutes them for g.mesh with NVG_AIR2NVVM_SPLICE=state (only the pipeline-state keys come from the driver).
#   mt   meshTriangle of fixtures/metaltest/mesh.ll (metal 32023): thread 0 writes the three vertices, the indices, the count
#   mt2  mt2.ll (by hand): each thread its own vertex, thread 1 the indices, thread 2 the count from threadgroup_position_in_grid
# Both draw g.mesh's fullscreen triangle with color at location 0 (g.frag reads none of it).
# usage: make_mesh.sh <air2nvvm> [<probe_stages> <NVIDIA lib dir>]   (with the last two, also a CPU compile as a check)
set -euo pipefail
cd "$(dirname "$0")"
A=$1; P=${2:-}; L=${3:-}; T=../../../tools; t=$(mktemp -d)
for s in mt:../../../air2nvvm/fixtures/metaltest/mesh.ll:meshTriangle mt2:mt2.ll:meshThreads; do
  n=${s%%:*}; r=${s#*:}; f=${r%%:*}; e=${r#*:}
  "$A" "$f" --entry "$e" --local-size 4,1,1 --link 'generated(5colorDv4_f)=0' -o "$t/$n.bc" --reflect "$t/$n.json"
  python3 -I "$T/air2glvc.py" "$t/$n.bc" "$t/$n.json" "$t/$n.raw.glvc" --opt 2
  python3 -I "$T/dp_template.py" apply ../../../interpose/dp-templates "$t/$n.raw.glvc" 5268 $n.glvc
  [ -n "$P" ] && NOTRACE=1 STAGES=reload,compile GLVCIN=$n.glvc UCOUT="$t/$n.nvuc" "$P" "$L" 3 | tail -1
done
rm -r "$t"
sha256sum mt.glvc mt2.glvc | cut -c1-16
