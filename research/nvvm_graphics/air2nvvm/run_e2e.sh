#!/bin/sh
# End-to-end on the CPU: Metal AIR -> air2nvvm -> GLVC -> NVIDIA GLVDeserializeGLVC + GLVCompileNVVMIRToUCode -> NVuc.
# usage: run_e2e.sh <air2nvvm> <probe_stages> <lib dir> <out dir>
set -eu
A=$1; P=$2; L=$3; O=$4; D=$(cd "$(dirname "$0")" && pwd); T=$D/../tools
mkdir -p "$O"
for f in "$D"/fixtures/*.air.ll; do
  n=$(basename "$f" .air.ll); st=${n##*.}
  "$A" "$f" -o "$O/$n.nvvm.bc" --link color=0,id=1
  python3 -I "$T/glvc.py" wrap "$D/templates/$st" "$O/$n.nvvm.bc" "$O/$n.glvc"
  NOTRACE=1 STAGES=reload,compile GLVCIN="$O/$n.glvc" UCOUT="$O/$n.nvuc" "$P" "$L" 3 | grep -E "compile\]|ucode|FAULT" | sed "s/^/$n: /"
  [ -f "$O/$n.nvuc" ] && python3 -I "$T/nvuc.py" info "$O/$n.nvuc" | sed "s/^/$n: /" | cut -c1-200
done
