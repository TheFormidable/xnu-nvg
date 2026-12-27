#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# llama-comparar.sh A B: compara en la tarjeta dos compilaciones del mismo llama.cpp, A (la de antes) y B (la nueva).
# Para cuando cambia cómo se compila CUDA aquí: otro clang, otra arquitectura (sm_120a) o la traducción de una opción
# de nvcc. A y B son carpetas de compilación de GUIA_DIR/llama.cpp, por su nombre, o rutas enteras; GUIA_DIR es, si no
# se dice, la carpeta donde está este clon (la disposición de tools/probar-guia-cuda.sh).
#   - A tiene que estar compilada, y no se toca. A B, si le falta algo, se la compila con el árbol tal como está ahora:
#     las opciones de la guía más las de CMAKE_B, o lo que le quede si se dejó a medias.
#   - En la tarjeta: test-backend-ops de B (cada operación contra la CPU) y después un modelo (MODELO=ruta de un .gguf;
#     sin él, el primero de ~/Downloads) RONDAS veces (3) con cada una, alternándolas y con las mismas capas en la
#     tarjeta (CAPAS; 30 es lo que cabe de Qwen3.5-9B Q4_K_M en 8 GB con el escritorio abierto).
# Cada orden espera su turno en la tarjeta (xnvg-cuda gpu); si la tarjeta apunta un error (Xid), no se le manda nada
# más. Salidas en GUIA_DIR/comparar-A-B: el texto de cada corrida en modelo-*.txt y lo demás en modelo-*.log.
# resumen.txt no lleva rutas y acaba en una línea RESULTADO.
set -u; export LC_ALL=C   # los números, con punto
[ $# = 2 ] || { sed -n '3,14p' "$0" | sed 's/^# \{0,1\}//'; exit 2; }
X=$(cd "$(dirname "$0")/.." && pwd); W=${GUIA_DIR:-$(dirname "$X")}; L=$W/llama.cpp
A=$1; [ "${A#/}" != "$A" ] || A=$L/$A; B=$2; [ "${B#/}" != "$B" ] || B=$L/$B; a=${A##*/}; b=${B##*/}
R=$W/comparar-$a-$b; n=1; while [ -e "$R.$n" ]; do n=$((n + 1)); done   # lo de una comparación anterior se aparta
[ ! -e "$R" ] || mv "$R" "$R.$n"; mkdir -p "$R"
M=${MODELO:-$(ls "$HOME"/Downloads/*.gguf 2>/dev/null | head -1)}; N=${RONDAS:-3}; C=${CAPAS:-30}
export NVG_GPU_OWNER="${NVG_GPU_OWNER:-llama-comparar}" NVG_VENDOR_ROOT="$X/vendor-local"
di() { echo "$*" | tee -a "$R/resumen.txt"; }
fin() { di "$2"; exit "$1"; }
hecha() { [ -x "$1/bin/llama-completion" ] && [ -x "$1/bin/test-backend-ops" ]; }
ver() { git -C "$1" rev-parse --short HEAD 2>/dev/null || echo "sin git"; }
: > "$R/resumen.txt"
hecha "$A" || fin 1 "A ($a) no está compilada: es la referencia y aquí no se compila"
# el código de tarjeta que lleva cada una dice con qué se compiló: la versión del PTX es la del clang (8.5 el 19.1.7,
# 8.7 el 20.1.7, 8.8 el 23.1.7) y el destino, la arquitectura
lleva() { local c; c=$(strings -a "$1"/bin/libggml-cuda* "$1/bin/llama-completion" 2>/dev/null | grep -E '^\.(target|version) ' | sort -u | tr '\n' ' '); echo "${c:-no se sabe }"; }
di "xnu-nvg $(ver "$X"), llama.cpp $(ver "$L"). A = $a, B = $b"
if ! hecha "$B"; then
  echo "== compilando B ($b)"
  { [ -r "$B/CMakeCache.txt" ] || "$X/tools/xnvg-cuda" cmake -S "$L" -B "$B" -DCMAKE_BUILD_TYPE=Release -DGGML_CUDA=ON -DGGML_METAL=OFF -DGGML_OPENMP=OFF -DLLAMA_BUILD_SERVER=OFF ${CMAKE_B:-}; } > "$R/compilar-B.txt" 2>&1 \
    && nice -n 10 "$X/tools/xnvg-cuda" cmake --build "$B" --target llama-completion test-backend-ops -j "${NVG_JOBS:-$(sysctl -n hw.physicalcpu 2>/dev/null || echo 4)}" >> "$R/compilar-B.txt" 2>&1 \
    && hecha "$B" || fin 1 "B ($b) no se compiló: mirar compilar-B.txt"
fi
c=$(lleva "$A"); di "A lleva código de tarjeta: ${c% }"; c=$(lleva "$B"); di "B lleva código de tarjeta: ${c% }"
ioreg -r -c XnuNvgRM -d 1 -w0 2>/dev/null | grep -q '"xnvg-uvm" = "ready"' || fin 1 "el driver no está cargado (o sin UVM): la tarjeta no se prueba"
tarjeta() {  # tarjeta NOMBRE -t SEGUNDOS ORDEN...: en la tarjeta; su salida en NOMBRE.txt y lo que apunta en NOMBRE.log. Deja $rc y $libre
  local n=$1; shift
  libre=$(ioreg -r -c NVGAccelerator -d 1 -w0 2>/dev/null | sed -n 's/.*"vramFreeBytes"=\([0-9][0-9]*\).*/\1/p' | head -1)
  libre=${libre:+$((libre / 1048576))}; local m=${libre:+$libre MiB}; echo "== $n (memoria libre en la tarjeta: ${m:-no se sabe})"
  "$X/tools/xnvg-cuda" gpu "$@" > "$R/$n.txt" 2> "$R/$n.log" && rc=0 || rc=$?
  [ $rc != 99 ] || fin 1 "la tarjeta apuntó un error (Xid) en $n: paro aquí, sin mandarle nada más"
}
tarjeta ops-B -t 1800 "$B/bin/test-backend-ops" test -b CUDA0
ops="$(grep -Eo '[0-9]+/[0-9]+ tests passed' "$R/ops-B.txt" | tail -1)"; ops=${ops:-sin cuenta}; opsrc=$rc
[ $opsrc = 0 ] && pasa="B pasa test-backend-ops ($ops)" || pasa="B falla en test-backend-ops ($ops, rc=$opsrc; mirar ops-B.txt)"
sin="no hay modelo (MODELO=ruta.gguf)"; [ -z "$M" ] || sin="no está el modelo ${M##*/}"
[ -f "$M" ] || fin 1 "RESULTADO: $pasa; la generación no se comparó: $sin"
di "test-backend-ops de B: $ops (rc=$opsrc). Modelo: ${M##*/}, $C capas pedidas, $N corridas con cada una"
malas=
for i in $(seq 1 "$N"); do for s in A B; do
  d=$A; [ $s = A ] || d=$B; n=modelo-$s-$i
  tarjeta "$n" -t 900 "$d/bin/llama-completion" -m "$M" -ngl "$C" -v -c 2048 -n 96 --seed 1 --temp 0 -no-cnv --no-warmup -p "Explain in two sentences what a GPU does."
  v=$(sed -n '/prompt eval time/d; s/.* eval time =.*[( ]\([0-9][0-9.]*\) tokens per second.*/\1/p' "$R/$n.log" | tail -1)
  # con -v escribe un "offloaded" por cada reparto que tantea: vale el último
  k=$(sed -n 's/.*offloaded \([0-9]*\/[0-9]*\) layers to GPU.*/\1/p' "$R/$n.log" | tail -1)
  [ $rc = 0 ] && [ -n "$v" ] && [ -s "$R/$n.txt" ] || { malas="$malas $n (rc=$rc)"; continue; }
  echo "$v" >> "$R/$s.tps"; echo "${k:-?}" >> "$R/$s.capas"; echo "${libre:-?}" >> "$R/$s.libre"
done; done
mediana() { sort -n "$1" 2>/dev/null | awk '{v[NR]=$1} END{if(NR)printf "%.2f",(NR%2?v[(NR+1)/2]:(v[NR/2]+v[NR/2+1])/2)}'; }
junta() { tr '\n' ' ' < "$1" 2>/dev/null | sed 's/ $//'; }
repite() { local i=2; while [ $i -le "$N" ]; do cmp -s "$R/modelo-$1-1.txt" "$R/modelo-$1-$i.txt" || return 1; i=$((i + 1)); done; }   # sin seq: el de macOS cuenta hacia atrás
for s in A B; do
  [ -s "$R/$s.tps" ] && di "$s: $(junta "$R/$s.tps") t/s (mediana $(mediana "$R/$s.tps")); capas $(sort -u "$R/$s.capas" | tr '\n' ' ' | sed 's/ $//'); memoria libre antes de cada corrida, en MiB: $(junta "$R/$s.libre")"
done
[ -z "$malas" ] || fin 1 "RESULTADO: no vale como comparación: falló o no dio su velocidad:$malas. $pasa"
ka=$(sort -u "$R/A.capas" | tr '\n' ' '); kb=$(sort -u "$R/B.capas" | tr '\n' ' ')
[ "$ka" = "$kb" ] && [ "$(echo $ka | wc -w | tr -d ' ')" = 1 ] || fin 1 "RESULTADO: no vale como comparación de velocidad: las capas en la tarjeta no fueron las mismas en todas las corridas (A: ${ka% }; B: ${kb% }). $pasa"
ma=$(mediana "$R/A.tps"); mb=$(mediana "$R/B.tps")
if ! repite A; then texto="A no repite su texto de una corrida a otra"; repite B || texto="ni A ni B repiten su texto de una corrida a otra"
elif ! repite B; then texto="B no repite su texto de una corrida a otra"
elif cmp -s "$R/modelo-A-1.txt" "$R/modelo-B-1.txt"; then texto="A y B escriben el mismo texto"
else texto="A y B escriben textos distintos (cada una repite el suyo)"; fi
di "RESULTADO: $pasa y genera a $mb t/s, frente a $ma de A ($(awk -v a="$ma" -v b="$mb" 'BEGIN{printf "%+.1f",(b-a)*100/a}') %). $texto."
[ $opsrc = 0 ]
