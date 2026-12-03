#!/bin/sh
# End to end on the CPU over real AIR (MetalTest compiled by Apple's Metal toolchain, fixtures/metaltest):
#   AIR -> air2nvvm -> air2glvc.py -> NVIDIA GLVDeserializeGLVC + GLVCompileNVVMIRToUCode -> NVuc (sm_120)
# usage: run_e2e.sh <air2nvvm> <probe_stages> <lib dir> <out dir>
# env: A2N_ARGS extra air2nvvm flags (e.g. "--buffers ssbo"), OPT glvOptLevel for air2glvc.py (NONE|1|2|3)
# Exit status is non-zero if any entry of the fixture list stops compiling.
set -u
A=$1; P=$2; L=$3; O=$4; D=$(cd "$(dirname "$0")" && pwd); T=$D/../tools
mkdir -p "$O"
python3 -I "$T/glvc_records.py" verify "$D/../results/620.70.06-sm120/records/catalog.json" || exit 1
bad=0
# module:entry pairs that must keep compiling (kernels with buffers, threadgroup memory, barriers, atomics,
# SIMD-group ops, textures; vertex and fragment functions with buffers and varyings)
for me in core:integerOracle core:floatOracle core:groupOracle core:atomicOracle core:textureWrite core:textureRead \
          core:testVert core:testFrag core:makeIndirect core:arrayMipOracle; do
  m=${me%%:*}; e=${me#*:}; f=$D/fixtures/metaltest/$m.air; b=$O/$m.$e
  keys=$(grep -o '!"air\.\(vertex_output\|fragment_input\)", !"[^"]*"' "$D/fixtures/metaltest/$m.ll" | sed 's/.*, !"\(.*\)"/\1/' | sort -u | awk '{printf "%s%s=%d", (NR>1?",":""), $0, NR-1}')
  if ! "$A" "$f" --entry "$e" -o "$b.bc" --reflect "$b.json" --local-size 64,1,1 ${keys:+--link "$keys"} ${A2N_ARGS:-}; then bad=1; continue; fi
  python3 -I "$T/air2glvc.py" "$b.bc" "$b.json" "$b.glvc" ${OPT:+--opt "$OPT"}
  rm -f "$b.nvuc"
  NOTRACE=1 STAGES=reload,compile GLVCIN="$b.glvc" UCOUT="$b.nvuc" "$P" "$L" 3 > "$b.log" 2>&1
  if [ -f "$b.nvuc" ]; then echo "$m:$e $(python3 -I "$T/nvuc.py" info "$b.nvuc" | grep -o "'instructions': [0-9]*")"
  else echo "$m:$e FAILED (see $b.log)"; bad=1; fi
done
exit $bad
