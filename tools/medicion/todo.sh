#!/bin/bash
# tools/medicion/todo.sh: mide el rendimiento del driver instalado de una vez. Compila las herramientas y lanza las pruebas
# cortas (unos minutos, sin sudo, sin tocar ajustes ni abrir apps). Toma el cerrojo de la GPU.
# Salida: ~/xnu-nvg-work/medicion/todo/<fecha>/resumen.txt
set -u
H=$(cd "$(dirname "$0")" && pwd); W=$HOME/xnu-nvg-work; B=$W/medicion/bin
mkdir -p "$W"
mkdir "$W/.gpu-lock" 2>/dev/null || { echo "la GPU está en uso: $(cat "$W/.gpu-lock/owner" 2>/dev/null)"; exit 3; }
echo "medicion/todo.sh $(date +%T)" > "$W/.gpu-lock/owner"; trap 'rm -rf "$W/.gpu-lock"' EXIT
O=$W/medicion/todo/$(date +%Y%m%d-%H%M%S); mkdir -p "$O"; R=$O/resumen.txt
{ sw_vers; git -C "$H" log -1 --format='repo %h'; cat "/Library/Application Support/xnu-nvg/reinicio.txt" 2>/dev/null; } > "$R"
"$H/compilar.sh" "$B" 2>&1 | tee -a "$R"
run() {   # nombre, orden...
  local n=$1; shift
  [ -x "$1" ] || { echo "== $n: no compilada" | tee -a "$R"; return; }
  echo "== $n" | tee -a "$R"
  perl -e 'alarm 300; exec @ARGV' env "${E[@]}" "$@" > "$O/$n.txt" 2>&1; local rc=$?
  case $n in gpu_*) sed "/proces/,$d" "$O/$n.txt" | head -30;; *) tail -12 "$O/$n.txt";; esac | tee -a "$R"; [ $rc -eq 0 ] || echo "$n rc=$rc" | tee -a "$R"
}
E=(NVG_MEDIR=1)
run gpu_antes "$B/nvg-gpu"
run pipelines "$B/bench_pipelines" 32 16
run eventos "$B/bench_eventos" 2000
E=(NVG_DONE_SPIN_US=0); run eventos_sin_giro "$B/bench_eventos" 2000
E=(NVG_MEDIR=1)
run escalador "$B/bench_vt"
run opengl "$B/glbench" 4000 300
run gpu_despues "$B/nvg-gpu"
echo; echo "Listo. Resumen: $R"
