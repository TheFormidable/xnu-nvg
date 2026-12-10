#!/bin/bash
# Build the ULP probe in the cloud:
#   probe.ll (gen_probe.py) -> probe.air
#   per kernel: air2nvvm --buffers table -> cpu_exec.py -> x86 object (formula error on the CPU)
#               air2nvvm --buffers ssbo  -> air2glvc.py --opt 2 -> splice with pb3's capture of the driver's GLVC of
#               the same interface (pb/payload/blobs/make_z.sh) -> NVIDIA GLVCompileNVVMIRToUCode (mode 3, CPU)
#               -> NVuc + SASS (nvdisasm, cloud only), in nv/ (Metal precision, the default) and nva/ (--math approx)
# usage: build.sh <air2nvvm> <probe_stages> <NVIDIA lib dir> <pb3 hook-d capture dir> <out dir>
# env: NVDISASM (path of nvdisasm). Exit status non-zero if a kernel air2nvvm supports fails to compile.
set -uo pipefail
A=$1; P=$2; L=$3; H=$4; O=$5
D=$(cd "$(dirname "$0")" && pwd); T=$D/../tools
mkdir -p "$O"/cpu "$O"/nv "$O"/nva
python3 -I "$D/gen_probe.py" "$O/probe.ll" "$O/manifest.json"
llvm-as-18 "$O/probe.ll" -o "$O/probe.air"
bad=0
for e in $(python3 -c "import json; print(' '.join(k['entry'] for k in json.load(open('$O/manifest.json'))))"); do
  if ! "$A" "$O/probe.air" --entry "$e" -o "$O/cpu/$e.bc" --reflect "$O/cpu/$e.json" --local-size 64,1,1 2> "$O/cpu/$e.err"; then
    echo "$e unsupported: $(cut -c1-120 "$O/cpu/$e.err")"; continue
  fi
  python3 -I "$D/cpu_exec.py" "$O/cpu/$e.bc" "$e" "$O/cpu/$e.o" || { bad=1; continue; }
  for v in metal approx; do   # approx: the bare MUFU lowering (--math approx), for the comparison on the GPU
    b=$O/nv/$e; [ $v = approx ] && b=$O/nva/$e
    "$A" "$O/probe.air" --entry "$e" -o "$b.bc" --reflect "$b.json" --local-size 64,1,1 --buffers ssbo --math $v || { bad=1; continue; }
    python3 -I "$T/air2glvc.py" "$b.bc" "$b.json" "$b.glvc" --opt 2
    python3 -c "import sys; sys.path.insert(0, '$T'); import glvc_splice as G; \
open('$b.sp.glvc', 'wb').write(G.splice(open('$b.glvc', 'rb').read(), open('$H/003-5-main.icd.glvc', 'rb').read()))" || { bad=1; continue; }
    rm -f "$b.nvuc"
    NOTRACE=1 STAGES=reload,compile GLVCIN="$b.sp.glvc" UCOUT="$b.nvuc" "$P" "$L" 3 > "$b.log" 2>&1
    if [ -f "$b.nvuc" ]; then
      python3 -I "$T/sass.py" dis "$b.nvuc" > "$b.sass"
      echo "$e $v $(grep -cv '^\s*$' "$b.sass") SASS"
    else echo "$e $v NVIDIA compile FAILED (see $b.log)"; [ $v = metal ] && bad=1; fi
  done
done
exit $bad
