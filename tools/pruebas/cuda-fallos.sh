#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# CUDA on the card when things go wrong, and the parts of its API nothing else tests. Run by Isaac in Terminal, in
# front of the Mac: it asks before each step that could take the screen down (bash 3.2).
#   bash tools/pruebas/cuda-fallos.sh COPY
# COPY: a checkout with build/libcuda.dylib (built there if it is not) and vendor-local/620.85.02.
# The programs are compiled from this script's own tree, so COPY's sources are left as they are.
#   1  native/cuda/cuda_dylib_paridad.c        API areas with no other test, checked by the CPU. No fault provoked.
#   2  native/cuda/cuda_dylib_fault.c paginas  unified memory under a storm of page faults. No fault provoked.
#   3  ... matar                               a process killed while its kernel runs
#   4  ... ilegal                              a real GPU fault (Xid): a write to an unmapped address
PATH=/usr/bin:/bin:/usr/sbin:/sbin
R=$(cd "$(dirname "$0")/../.." && pwd -P)
die() { echo "PARO: $*" >&2; exit 1; }
C=${1:?"uso: bash $0 COPIA (con build/libcuda.dylib y vendor-local/620.85.02)"}
C=$(cd "$C" && pwd -P) || die "no existe $1"
[ "$(uname -s)" = Darwin ] || die "solo en el Mac"
[ -t 0 ] || die "solo desde Terminal, por Isaac"
ask() { printf '%s [s/N] ' "$1"; local r=; read -r r; [ "$r" = s ]; }

L=$HOME/xnu-nvg-work/.gpu-lock
mkdir -p "$HOME/xnu-nvg-work"
mkdir "$L" 2>/dev/null || die "GPU ocupada: $(cat "$L/owner" 2>/dev/null || echo 'sin dueño anotado')"
echo "cuda-fallos.sh con Isaac" > "$L/owner"
trap 'rm -rf "$L"; sync' EXIT; trap 'exit 130' INT TERM HUP

O=$HOME/xnu-nvg-work/cuda-fallos/$(date +%Y%m%d-%H%M%S); mkdir -p "$O" || die "no puedo crear $O"
B=$O/bin; mkdir -p "$B"
echo "registro: $O"
if [ ! -e "$C/build/libcuda.dylib" ]; then
  echo "compilando libcuda.dylib en $C ..."
  bash "$C/native/cuda/build_cuda_dylib.sh" "$C/build" > "$O/dylib-build.txt" 2>&1 || die "build_cuda_dylib.sh (ver $O/dylib-build.txt)"
fi
cc() { xcrun --sdk macosx clang -arch x86_64 -std=c11 -O2 -Wall -Wextra "$@" -L"$C/build" -lcuda -Wl,-rpath,"$C/build"; }
cc "$R/native/cuda/cuda_dylib_fault.c" -o "$B/fault" > "$O/compilar.txt" 2>&1 || die "no compila cuda_dylib_fault.c (ver $O/compilar.txt)"
I=$C/vendor-local/cuda-sdk/include
paridad=0
if [ -r "$I/cuda.h" ]; then
  cc -isystem "$I" "$R/native/cuda/cuda_dylib_paridad.c" -o "$B/paridad" >> "$O/compilar.txt" 2>&1 && paridad=1 || echo "AVISO: no compila cuda_dylib_paridad.c (ver $O/compilar.txt)"
else echo "AVISO: sin $I/cuda.h no se compila la prueba de paridad"; fi

ws() { pgrep -x WindowServer | head -1; }
xid() { ioreg -r -c XnuNvgRM -d 1 -w0 2>/dev/null | grep '"xnvg-xid"' | sed 's/.*"count"=\([0-9]*\).*/\1/' | head -1; }
ioreg -r -c XnuNvgRM -d 1 -w0 2>/dev/null | grep -q '"xnvg-uvm" = "ready"' || die "XnuNvgRM sin UVM en este arranque"
ws0=$(ws); xid0=$(xid); t0=$(date '+%Y-%m-%d %H:%M:%S')
{ date; sysctl -n kern.boottime; kextstat -l 2>/dev/null | grep -i xnu-nvg; git -C "$C" log -1 --oneline; echo "WindowServer $ws0, xnvg-xid $xid0"; } > "$O/estado.txt" 2>&1
fallos=0
# paso NAME PROGRAM [ARG]: runs it, then says whether the desktop and the Xid count are as they were
paso() {
  local n=$1; shift
  echo "== $n"
  "$@" 2>&1 | tee "$O/$n.txt"
  local r=${PIPESTATUS[0]} w x
  w=$(ws); x=$(xid)
  [ "$r" = 0 ] || fallos=$((fallos + 1))
  echo "== $n: salida $r, WindowServer $([ "$w" = "$ws0" ] && echo el mismo || echo "CAMBIADO ($ws0 -> $w)"), xnvg-xid $xid0 -> $x" | tee -a "$O/resumen.txt"
  [ "$w" = "$ws0" ] || die "WindowServer cambió: no sigo (registro en $O)"
  sync
}

ask "Pruebas de CUDA sin provocar fallos (1-2 min). Son caminos nuevos del driver: guarda tu trabajo. ¿Empezar?" || exit 0
[ $paridad = 1 ] && paso paridad "$B/paridad"
paso paginas "$B/fault" paginas
if [ "$(xid)" != "$xid0" ]; then
  echo "Ha habido un Xid sin provocarlo: no paso a las pruebas con fallo." | tee -a "$O/resumen.txt"
elif ask "Ahora matar un proceso con la GPU trabajando y después UN FALLO REAL de GPU. La pantalla podría quedarse negra. ¿Seguir?"; then
  paso matar "$B/fault" matar
  paso ilegal "$B/fault" ilegal
fi
/usr/bin/log show --start "$t0" --style compact --predicate 'processID == 0 AND (eventMessage CONTAINS "Xid" OR eventMessage CONTAINS "assert" OR eventMessage CONTAINS "NVRM")' > "$O/nucleo.log" 2>/dev/null
echo "Xid en el registro: $(grep -c 'Xid' "$O/nucleo.log" 2>/dev/null) líneas" | tee -a "$O/resumen.txt"
echo; echo "===== RESUMEN ($fallos pasos con fallo) ====="; cat "$O/resumen.txt"
grep -hE '^CUDA_(FAULT|PARIDAD) ' "$O"/paridad.txt "$O"/paginas.txt "$O"/matar.txt "$O"/ilegal.txt 2>/dev/null | tee -a "$O/resumen.txt"
echo "registro: $O"
