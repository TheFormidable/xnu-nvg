#!/bin/bash
# tools/cuda-libs-prueba.sh: GPU check of the new CUDA libraries, for a person at the Terminal. Waits for the shared GPU
# lock, runs cuBLAS (already validated, as a control) and then one library per process, stops at the first Xid, and
# keeps the outputs in k1-results/cuda-libs1. With arguments (e.g. cudnn) only those libraries, in k1-results/cuda-libs2. Needs native/build_inproc.sh and native/cuda/build_cuda_dylib.sh done.
set -u
export NVG_STDERR=1   # the runtime's own lines too, which it keeps out of a program's output (native/nvg_stderr.h)
X=$(cd "$(dirname "$0")/.." && pwd); O=$X/k1-results/cuda-libs1; [ $# = 0 ] || O=$X/k1-results/cuda-libs2; mkdir -p "$O"
[ -x "$X/build/cuda_libs_gpu" ] || { echo "falta compilar: native/build_inproc.sh y native/cuda/build_cuda_dylib.sh"; exit 2; }
ioreg -r -c XnuNvgRM -d 1 -w0 | grep -q '"xnvg-uvm" = "ready"' || { echo "NVGRM sin UVM en este arranque: no se prueba"; exit 2; }
L=$HOME/xnu-nvg-work/.gpu-lock
until mkdir "$L" 2>/dev/null; do echo "GPU ocupada por: $(cat "$L/owner" 2>/dev/null); espero..."; sleep 15; done
echo "Isaac: librerias CUDA $(date)" > "$L/owner"; trap 'rm -rf "$L"' EXIT; trap 'exit 130' INT TERM
start=$(date '+%Y-%m-%d %H:%M:%S')
xid() { log show --start "$start" --predicate 'eventMessage CONTAINS "Xid"' 2>/dev/null | grep 'NVRM.*Xid' > "$O/xid.txt"; }
run() {  # run NAME COMMAND...
  local n=$1; shift
  echo "== $n"; NVG_OPTIONAL_TRACE=1 perl -e 'alarm shift; exec @ARGV' 600 "$@" > "$O/$n.txt" 2>&1; local rc=$?
  l=$(grep -E '^(CUDA_LIBS|CUBLAS_DYLIB_GPU) ' "$O/$n.txt" | tail -1); echo "$n rc=$rc ${l:-$(tail -1 "$O/$n.txt")}" | cut -c1-200 | tee -a "$O/resumen.txt"
  if xid; then echo "Xid detectado: paro (ver $O/xid.txt)" | tee -a "$O/resumen.txt"; exit 1; fi
}
: > "$O/resumen.txt"
[ $# = 0 ] && [ -x "$X/build/cublas_dylib_gpu" ] && run cublas "$X/build/cublas_dylib_gpu"
[ $# = 0 ] && set -- curand cufft cusparse cusolver npp nvjpeg cudnn cupti
for n in "$@"; do run "$n" "$X/build/cuda_libs_gpu" "$n"; done
echo "Listo. Resumen:"; cat "$O/resumen.txt"
