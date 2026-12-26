#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# probar-guia-cuda.sh [gpu]: repite docs/OTROS-MOTORES.md de principio a fin en este Mac, en una carpeta propia
# (~/xnu-nvg-work/guia-motores, o GUIA_DIR): clona xnu-nvg, `xnvg-cuda setup`, el ejemplo y llama.cpp sin modificar.
# Con "gpu" sigue con las tres órdenes de «Probar en GPU»: el ejemplo, llama.cpp contra la CPU y un modelo (MODELO=ruta
# de un .gguf; sin él, el primero de ~/Downloads). Sin sudo, y nada fuera de esa carpeta. Cada paso deja su salida en
# resultado/NOMBRE.txt y una línea en resultado/estado.txt, que acaba en "FIN todo", en "FIN compilado (sin tarjeta)" o
# en "FIN" y lo que falló. Antes de cada orden en la tarjeta apunta cuánta memoria le queda libre: con otro programa que
# tenga un modelo cargado, fallan por falta de memoria.
# Tarda más de una hora. Para dejarlo corriendo:  nohup tools/probar-guia-cuda.sh gpu > /dev/null 2>&1 &
set -u
W=${GUIA_DIR:-$HOME/xnu-nvg-work/guia-motores}; X=$W/xnu-nvg; L=$W/llama.cpp; R=$W/resultado; mkdir -p "$R"
M=${MODELO:-$(ls "$HOME"/Downloads/*.gguf 2>/dev/null | head -1)}
export NVG_GPU_OWNER="${NVG_GPU_OWNER:-probar-guia-cuda}"
export NVG_VENDOR_ROOT="$X/vendor-local"   # todo en esta carpeta, haya lo que haya en el Mac o en el entorno
fin() { echo "FIN $2" >> "$R/estado.txt"; echo "FIN $2 (detalle en $R)"; exit "$1"; }
ejecuta() {  # ejecuta NOMBRE ORDEN...: guarda su salida y apunta cómo acabó y cuánto tardó
  local n=$1 t0 rc; shift; t0=$(date +%s); echo "$(date '+%H:%M:%S') empieza $n" >> "$R/estado.txt"
  "$@" > "$R/$n.txt" 2>&1; rc=$?
  echo "$(date '+%H:%M:%S') $n rc=$rc $(( $(date +%s) - t0 )) s" >> "$R/estado.txt"; return $rc
}
paso() { ejecuta "$@" || fin 1 "falló $1"; }   # al compilar, lo que falla acaba ahí
mal=
vram() {  # MiB libres en la tarjeta, como los publica el driver (NVGAccelerator); nada si no lo dice
  local b; b=$(ioreg -r -c NVGAccelerator -d 1 -w0 2>/dev/null | sed -n 's/.*"vramFreeBytes"=\([0-9][0-9]*\).*/\1/p' | head -1)
  [ -z "$b" ] || echo "$((b / 1048576)) MiB"
}
tarjeta() {  # en la tarjeta, lo que falla deja probar lo demás, salvo que la tarjeta diera un error (Xid: 99)
  local rc=0 v; v=$(vram); echo "memoria libre en la tarjeta: ${v:-no se sabe}" >> "$R/estado.txt"
  ejecuta "$@" || rc=$?
  [ $rc != 99 ] || fin 1 "la tarjeta dio un error (Xid) en $1: no se le manda nada más"
  [ $rc = 0 ] || mal="$mal $1"
}
echo "== $(date) macOS $(sw_vers -productVersion 2>/dev/null) ${1:-sin tarjeta}" >> "$R/estado.txt"
libre=$(df -g "$HOME" | awk 'NR==2{print $4}'); echo "libre en disco: ${libre:-?} GB" >> "$R/estado.txt"
[ "${libre:-0}" -ge 30 ] || fin 1 "sin sitio en disco: hacen falta 30 GB libres"
# los dos primeros pasos de la guía
[ -d "$X/.git" ] || paso 1-clon git clone --branch "${XNVG_REF:-claude/nvga-24H241}" "${XNVG_REPO:-https://github.com/TheFormidable/xnu-nvg.git}" "$X"
echo "xnu-nvg $(git -C "$X" rev-parse --short HEAD)" >> "$R/estado.txt"
paso 2-setup nice -n 10 "$X/tools/xnvg-cuda" setup
paso 3-ejemplo nice -n 10 "$X/tools/xnvg-cuda" test
# llama.cpp sin modificar, en el commit probado, con las órdenes de la guía
c=$(sed -n 's/^LLAMA_COMMIT=//p' "$X/tools/cuda-llama.sh")
[ -d "$L/.git" ] || { git init -q "$L" && git -C "$L" fetch -q --depth 1 "${LLAMA_REPO:-https://github.com/ggml-org/llama.cpp}" "$c" && git -C "$L" checkout -q FETCH_HEAD; } || fin 1 "llama.cpp no se descargó"
paso 4-llama-cmake nice -n 10 "$X/tools/xnvg-cuda" cmake -S "$L" -B "$L/build" -DCMAKE_BUILD_TYPE=Release -DGGML_CUDA=ON -DGGML_METAL=OFF -DGGML_OPENMP=OFF -DLLAMA_BUILD_SERVER=OFF
paso 5-llama-compilar nice -n 10 "$X/tools/xnvg-cuda" cmake --build "$L/build" --target llama-completion test-backend-ops -j "${NVG_JOBS:-$(sysctl -n hw.physicalcpu 2>/dev/null || echo 4)}"
[ "${1:-}" = gpu ] || fin 0 "compilado (sin tarjeta)"
# la tarjeta: las tres órdenes de «Probar en GPU»; cada una espera su turno, tiene límite de tiempo y mira si hubo Xid
ioreg -r -c XnuNvgRM -d 1 -w0 | grep -q '"xnvg-uvm" = "ready"' || fin 1 "compilado, pero el driver no está cargado (o sin UVM): la tarjeta no se prueba"
tarjeta 6-gpu-ejemplo "$X/tools/xnvg-cuda" test gpu
tarjeta 7-gpu-ops "$X/tools/xnvg-cuda" gpu -t 1800 "$L/build/bin/test-backend-ops" test -b CUDA0
if [ -f "$M" ]; then
  echo "modelo: $M" >> "$R/estado.txt"
  tarjeta 8-gpu-modelo "$X/tools/xnvg-cuda" gpu -t 900 "$L/build/bin/llama-completion" -m "$M" -v -c 2048 -n 96 --seed 1 --temp 0 -no-cnv --no-warmup -p "Explain in two sentences what a GPU does."
elif [ -n "$M" ]; then mal="$mal 8-gpu-modelo (no está $M)"
else mal="$mal 8-gpu-modelo (sin modelo: MODELO=ruta.gguf)"; fi
[ -z "$mal" ] || fin 1 "en la tarjeta falló:$mal"
fin 0 "todo"
