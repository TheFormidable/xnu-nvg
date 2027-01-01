#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# probar-guia-cuda.sh: comprueba en este Mac lo que docs/OTROS-MOTORES.md promete a quien hace un motor. Con CUDA instalada,
# el código de su autor, sin tocar, compila con la orden de su documentación y su opción de CUDA, y lo que sale arranca.
# Todo corre como en una Terminal recién abierta: sin una variable de este proyecto, y en el PATH solo lo del sistema, nvcc,
# cmake, go y cargo.
#   probar-guia-cuda.sh [gpu] [ultima] [MOTOR...]
#     MOTOR    muestra (los archivos de ejemplo de la guía, sacados de ella), llama.cpp, ollama, strata, polystrata,
#              whisper.cpp, stable-diffusion.cpp, koboldcpp, ctranslate2 o candle. Si no se dice ninguno, la muestra y llama.cpp
#     ultima   la última versión que haya publicado el autor de cada motor, en vez de la fijada aquí
#     gpu      después, en la tarjeta: la muestra, las tarjetas que ve llama.cpp, el ejemplo de candle, y un modelo en
#              llama.cpp y en Ollama
#              (MODELO=archivo.gguf; si no, el primero de ~/Downloads). Empieza con la tarjeta por debajo de 55 °C, corta a
#              los 70 y, si la tarjeta da un error (Xid), no le manda nada más
# Todo queda en ~/xnu-nvg-work/guia-cuda (o GUIA_DIR), que se puede borrar entera. Cada paso deja su salida en
# resultado/NOMBRE.txt y una línea en resultado/estado.txt, que acaba en "FIN todo" o en "FIN" y lo que falló.
# NVG_CUDA_PREFIX: si CUDA no está instalada en /usr/local.
# Strata y PolyStrata llevan un cambio en un archivo, el de su rama de Mac: engine/src/core/pinned.cu usa linux/mman.h, que
# macOS no tiene. Es del motor: no hay CUDA que lo arregle.
set -u
yo=$(cd "$(dirname "$0")" && pwd -P)/$(basename "$0"); H=$(dirname "$yo"); G=$H/../docs/OTROS-MOTORES.md
P=${NVG_CUDA_PREFIX:-/usr/local}; W=${GUIA_DIR:-$HOME/xnu-nvg-work/guia-cuda}; R=$W/resultado; L=$W/limpio
PREGUNTA="Explain in two sentences what a GPU does."

if [ "${1:-}" = --ollama ]; then   # --ollama MODELO, dentro del turno de la tarjeta: su servidor, el modelo y dos preguntas
  cd "$W/ollama" || exit 1; puerto=127.0.0.1:11999   # no el suyo: puede haber otro Ollama abierto
  o() { "$L" env OLLAMA_HOST=$puerto ./ollama "$@"; }
  "$L" env OLLAMA_HOST=$puerto ./ollama serve > "$R/gpu-ollama-servidor.txt" 2>&1 & s=$!
  trap 'o rm prueba > /dev/null 2>&1; kill $s 2> /dev/null; wait $s 2> /dev/null' EXIT; n=0
  until curl -s -o /dev/null http://$puerto/api/version; do n=$((n + 1)); [ $n -lt 60 ] && kill -0 $s 2> /dev/null || exit 1; sleep 1; done
  printf 'FROM %s\n' "$2" > "$W/Modelfile"
  o create prueba -f "$W/Modelfile" && o run prueba --verbose "$PREGUNTA" && o run prueba --verbose "$PREGUNTA"; exit $?
fi

gpu=; ultima=; motores=; mal=
for a; do case $a in
  gpu) gpu=1 ;; ultima) ultima=1 ;; muestra|llama.cpp|ollama|strata|polystrata|whisper.cpp|stable-diffusion.cpp|koboldcpp|ctranslate2|candle) motores="$motores $a" ;;
  *) sed -n '3,21p' "$yo" | sed 's/^# \{0,1\}//'; exit 2 ;;
esac; done
motores=${motores:- muestra llama.cpp}; J=${NVG_JOBS:-$(getconf _NPROCESSORS_ONLN)}
mkdir -p "$R" "$W/casa" || exit 1
di() { echo "$(date '+%H:%M:%S') $*" | tee -a "$R/estado.txt"; }
fin() { di "FIN $2"; exit "$1"; }
paso() {   # paso NOMBRE ORDEN...: su salida, a un archivo. Si falla, enseña sus errores y acaba
  local n=$1 s=$SECONDS rc=0; shift
  "$@" > "$R/$n.txt" 2>&1 || rc=$?
  di "$n rc=$rc $((SECONDS - s)) s"
  [ $rc = 0 ] || { grep -n 'error[: ]\|Error ' "$R/$n.txt" | head -10 | cut -c1-300; tail -15 "$R/$n.txt" | cut -c1-300; fin 1 "falló $n"; }
}
arranca() {   # arranca NOMBRE TEXTO ORDEN...: abre, encuentra sus librerías y escribe TEXTO. Sin usar la tarjeta: se le esconde
  local n=$1 q=$2; shift 2
  paso "$n" perl -e 'alarm shift; exec @ARGV' 120 "$L" env CUDA_VISIBLE_DEVICES=-1 "$@"
  dice "$n" "$q"
}
dice() { grep -Eq "$2" "$R/$1.txt" || { tail -5 "$R/$1.txt" | cut -c1-300; fin 1 "$1 no dice «$2»"; }; }

di "== macOS $(sw_vers -productVersion 2> /dev/null):$motores${gpu:+, en la tarjeta}"
[ -x "$P/cuda/bin/nvcc" ] || fin 1 "CUDA no está instalada en $P: tools/xnvg-cuda setup y tools/xnvg-cuda instalar"
# el entorno de quien abre Terminal: el PATH de macOS y, al final, lo que se instala con /etc/paths.d, como nuestro nvcc. cmake
# go y cargo son los de este Mac; si no tiene cmake, el que bajó setup
camino=$P/bin:/usr/bin:/bin:/usr/sbin:/sbin:$P/cuda/bin
for o in cmake go cargo; do
  b=$(command -v $o || ls "$P"/cuda/bin/../../cuda-build/$o-*/CMake.app/Contents/bin/$o 2> /dev/null | head -1)
  [ -z "$b" ] || camino=$camino:$(dirname "$b")
done
printf '#!/bin/bash\nexec env -i HOME="%s" USER="$USER" TMPDIR="${TMPDIR:-/tmp}" TERM=dumb PATH="%s" "$@"\n' "$W/casa" "$camino" > "$L" && chmod +x "$L"
# para qué tarjeta: la de este Mac, que es lo que piden las órdenes de los motores; si no tiene, hay que nombrar una
arq=120; ! "$L" nvidia-smi -L 2> /dev/null | grep -q '^GPU 0' || arq=native
di "$("$L" nvcc --version | sed -n 4p), para: $arq"

muestra() {
  local f; rm -rf "$W/muestra"; mkdir "$W/muestra"; cd "$W/muestra" || exit 1
  for f in CMakeLists.txt suma.cu main.cpp Makefile hay_cuda.c; do   # en la guía, **`NOMBRE`** y debajo su contenido
    awk -v n="**\`$f\`**" '$0 == n { f = 1; next } f == 1 && /^```/ { f = 2; next } f == 2 && /^```/ { exit } f == 2' "$G" | sed "s,/usr/local/cuda,$P/cuda," > "$f"
    [ -s "$f" ] || fin 1 "la guía no trae $f"
  done
  paso muestra-cmake "$L" sh -c 'cmake -B build -DMI_MOTOR_CUDA=ON && cmake --build build'
  paso muestra-sin-cuda "$L" sh -c 'cmake -B sin && cmake --build sin'
  paso muestra-make "$L" make
  paso muestra-dlopen "$L" cc hay_cuda.c -o hay_cuda
  arranca muestra-1 ': 3$' build/mi_motor; arranca muestra-2 ': 3$' sin/mi_motor; arranca muestra-3 ': 3$' ./mi_motor
  arranca muestra-4 '^0 tarjetas, error 100$' ./hay_cuda
}
red() { local i; for i in 1 2 3; do ! "$@" || return 0; sleep 5; done; return 1; }   # lo que baja algo, otra vez si se corta
trae() { red git -C "$S" fetch -q --depth 1 "$@"; }
codigo() {   # codigo URL VERSIÓN [ETIQUETAS]: el de su autor, en $S. Sin ETIQUETAS, sus versiones no llevan número
  local v=$2
  if [ -n "$ultima" ]; then
    if [ -n "${3:-}" ]; then v=$(git ls-remote --tags --refs --sort=-v:refname "$1" | sed 's,.*refs/tags/,,' | grep -E "$3" | head -1)
    else v=$(git ls-remote "$1" HEAD | cut -f1); fi
  fi
  [ -n "$v" ] || fin 1 "no se sabe qué versión de $1"
  [ -d "$S/.git" ] || git init -q "$S"
  [ "$(git -C "$S" rev-parse -q --verify HEAD)" = "$v" ] || { trae "$1" "$v" && git -C "$S" checkout -qf FETCH_HEAD; } || fin 1 "no se pudo bajar $1 $v"
  di "$1 $v"
}
piezas() { red git -C "$S" submodule update -q --init --recursive --depth 1 || fin 1 "no se pudieron bajar las piezas de $1"; }
para_mac() {   # para_mac URL BASE URL_DE_LA_RAMA COMMIT ARCHIVO: el cambio de la rama de Mac en ese archivo, y solo en él
  toca=$5; git -C "$S" diff --quiet -- "$5" || return 0
  { trae "$1" "$2" && trae "$3" "$4" && git -C "$S" diff "$2" "$4" -- "$5" | git -C "$S" apply; } || fin 1 "el cambio de $5 no entra"
}
motor() {   # motor NOMBRE: su código, la orden de su documentación y lo que sale
  local S=$W/$1 toca= b t=strata arr=()
  [ $arq = native ] || arr=(-DCMAKE_CUDA_ARCHITECTURES=$arq)   # con tarjeta no se dice nada a los que usan ggml: la buscan ellos
  case $1 in
  llama.cpp) codigo https://github.com/ggml-org/llama.cpp "$(sed -n 's/^LLAMA_COMMIT=//p' "$H/cuda-llama.sh")" '^b[0-9]+$'; cd "$S" || exit 1
    paso $1-configurar "$L" cmake -B build -DGGML_CUDA=ON -DGGML_METAL=OFF ${arr[@]+"${arr[@]}"}
    paso $1-compilar "$L" cmake --build build --config Release -j "$J"; b=build/bin/libggml-cuda.dylib ;;
  ollama) codigo https://github.com/ollama/ollama 8a71c43b48a2f3adc89651b62d0ee95060f08cea '^v[0-9.]+$'; cd "$S" || exit 1   # v0.40.25
    paso $1-configurar "$L" cmake -S llama/server --preset darwin -DGGML_CUDA=ON -DGGML_METAL=OFF -DCMAKE_CUDA_ARCHITECTURES=$arq
    paso $1-compilar "$L" cmake --build build/llama-server-darwin --target llama-server --parallel "$J"
    red "$L" go mod download > "$R/$1-piezas.txt" 2>&1 || fin 1 "no se pudieron bajar las piezas de $1"
    paso $1-go "$L" go build -trimpath .; b=build/llama-server-darwin/bin/llama-server ;;
  whisper.cpp) codigo https://github.com/ggml-org/whisper.cpp 96ec4d9823e9d0211944172da35f9f29134af990 '^v[0-9.]+$'; cd "$S" || exit 1   # v1.9.6
    paso $1-configurar "$L" cmake -B build -DGGML_CUDA=ON -DGGML_METAL=OFF ${arr[@]+"${arr[@]}"}
    paso $1-compilar "$L" cmake --build build --config Release -j "$J"; b=$(find build -name libggml-cuda.dylib | head -1) ;;
  stable-diffusion.cpp) codigo https://github.com/leejet/stable-diffusion.cpp 400a53052b71177602590abfb33f8a39829d7d0a; piezas $1; cd "$S" || exit 1   # 27-dic-2026
    paso $1-configurar "$L" cmake -B build -DSD_CUDA=ON -DGGML_METAL=OFF ${arr[@]+"${arr[@]}"}
    paso $1-compilar "$L" cmake --build build --config Release -j "$J"; b=build/bin/sd-cli ;;
  koboldcpp) codigo https://github.com/LostRuins/koboldcpp e44117d70a35033d38ba231ba7930f167ead5358 '^v[0-9.]+$'; cd "$S" || exit 1   # 23-dic-2026
    paso $1-compilar "$L" make "-j$J" LLAMA_CUBLAS=1 koboldcpp_cublas; b=koboldcpp_cublas.so ;;
  ctranslate2) codigo https://github.com/OpenNMT/CTranslate2 9682411cc1fe1251617838ea02e70fa91112159b '^v[0-9.]+$'; piezas $1; cd "$S" || exit 1   # v4.9.5
    paso $1-configurar "$L" cmake -B build -DWITH_CUDA=ON -DWITH_MKL=OFF -DWITH_ACCELERATE=ON -DOPENMP_RUNTIME=NONE -DCMAKE_CUDA_ARCHITECTURES=$arq
    paso $1-compilar "$L" cmake --build build --config Release -j "$J"; b=build/libctranslate2.dylib ;;
  candle) codigo https://github.com/huggingface/candle 31f35b147389700ed2a178ee66a91c3cc25cc80d '^[0-9.]+$'; cd "$S" || exit 1   # 0.11.0
    [ $arq = native ] || arr=(CUDA_COMPUTE_CAP=$arq)   # la busca él con nvidia-smi
    paso $1-compilar "$L" env RUSTUP_HOME="${RUSTUP_HOME:-$HOME/.rustup}" CARGO_HOME="$W/cargo" ${arr[@]+"${arr[@]}"} cargo build --release --features cuda -p candle-core --example cuda_basics
    b=target/release/examples/cuda_basics ;;
  *)
    if [ $1 = strata ]; then set -- $1 https://github.com/Niko1221/Strata 64056e7d70b1a39ab2a69bb5bb33896e881a7bfd https://github.com/TheFormidable/Strata 6477d69f1d3a74f5fec5a1cedcae877f38bee5c8
    else t=strata-poly; set -- $1 https://github.com/simplexai-labs/PolyStrata 739e18e914e553b53e9042810c6def0e7904d006 https://github.com/TheFormidable/PolyStrata 4f1980e6e305b727b77d2a6c73d2c819ff701162; fi
    codigo $2 $3 '^v[0-9.]+$'; para_mac $2 $3 $4 $5 engine/src/core/pinned.cu; cd "$S" || exit 1
    paso $1-configurar "$L" cmake -S engine -B build -DCMAKE_BUILD_TYPE=Release -DSTRATA_ENABLE_CUDA=ON -DCMAKE_CUDA_ARCHITECTURES=$arq
    paso $1-compilar "$L" cmake --build build --target $t "-j$J"; b=$(find build -name $t -type f | head -1) ;;
  esac
  [ "$(git status --porcelain --untracked-files=no | cut -c4-)" = "$toca" ] || { git status --short --untracked-files=no; fin 1 "$1: al compilar cambió su código"; }
  [ -e "$b" ] || fin 1 "$1 compiló sin su parte de CUDA"
  otool -L "$b" | grep -q "$P/cuda/lib/libcudart\.12\.dylib" || { otool -L "$b"; fin 1 "$1 no busca CUDA donde está instalada"; }
  ! otool -l "$b" | grep -A2 LC_RPATH | grep -q "$(dirname "$H")/" || fin 1 "$1 lleva dentro la carpeta de este repositorio"
  t=$(strings -a "$b" | LC_ALL=C sed -n 's/^\.target \(sm_[0-9a-f]*\).*/\1/p' | sort -u | tr '\n' ' '); t=${t% }
  [ -n "$t" ] || fin 1 "$1 no lleva código de tarjeta"
  if [ -n "$toca" ]; then toca="con el cambio de ${toca##*/}"; else toca="sin tocar"; fi
  di "$1: compilado para $t; su código, $toca"
  case $1 in
  llama.cpp) arranca $1-arranca . build/bin/llama-bench --list-devices ;;
  ollama) arranca $1-arranca version ./ollama --version; arranca $1-servidor . "$b" --list-devices ;;
  whisper.cpp) arranca $1-arranca usage build/bin/whisper-cli --help ;;
  stable-diffusion.cpp) arranca $1-arranca '[Uu]sage' "$b" --help ;;
  koboldcpp) arranca $1-arranca CDLL python3 -c 'import ctypes; print(ctypes.CDLL("./koboldcpp_cublas.so"))' ;;
  ctranslate2) arranca $1-arranca device build/cli/ct2-translator --help ;;
  candle) arranca $1-arranca NO_DEVICE sh -c '"$0" 2>&1; [ $? = 1 ]' "$b" ;;   # sin tarjeta que ver, lo dice y acaba en 1
  *) arranca $1-arranca '^ +--gpu|^ +--model|^usage' sh -c '"$0" --help; [ $? -le 2 ]' "$b" ;;   # enseña su ayuda y acaba en 2
  esac
}
for m in $motores; do if [ $m = muestra ]; then muestra; else motor $m; fi; done
[ -n "$gpu" ] || fin 0 "todo (sin usar la tarjeta)"

# --- en la tarjeta. xnvg-cuda gpu espera el turno, pone el límite de tiempo y mira si la tarjeta dio un error; aquí, los grados
[ $arq = native ] || fin 1 "compilado, pero este Mac no tiene tarjeta o su driver no está cargado"
export NVG_GPU_OWNER="probar-guia-cuda.sh $$"; T=$R/grados.txt
"$L" nvidia-smi --query-gpu=temperature.gpu --format=csv,noheader,nounits -l 2 > "$T" 2> /dev/null & termometro=$!
trap 'kill $termometro 2> /dev/null' EXIT; trap 'exit 130' INT TERM
grados() { tail -1 "$T" | tr -cd 0-9; }
en_tarjeta() {   # en_tarjeta SEGUNDOS NOMBRE ORDEN...: lo que falla deja probar lo demás, salvo un error de la tarjeta o el calor
  local s=$1 n=$2 p c rc=0 m=0 corte= i=0 t; shift 2
  until c=$(grados); [ -n "$c" ] && [ "$c" -lt 55 ]; do i=$((i + 1)); [ $i -lt 300 ] || fin 1 "la tarjeta sigue a ${c:-no se sabe cuántos} °C"; sleep 1; done
  t=$SECONDS; perl -e 'setpgrp(0, 0); exec @ARGV' "$H/xnvg-cuda" gpu -t "$s" "$@" > "$R/$n.txt" 2>&1 & p=$!
  while kill -0 $p 2> /dev/null; do
    c=$(grados); [ "${c:-0}" -le $m ] || m=$c
    if [ "${c:-0}" -ge 70 ]; then corte=", cortada por calor"; kill -TERM -$p 2> /dev/null; sleep 2; break; fi
    sleep 0.5
  done
  [ -z "$corte" ] || kill -KILL -$p 2> /dev/null
  wait $p 2> /dev/null || rc=$?; kill -KILL -$p 2> /dev/null   # y que no quede nada suyo en la tarjeta
  c=${NVG_GPU_LOCK:-$HOME/xnu-nvg-work/.gpu-lock}; ! grep -qs "^$NVG_GPU_OWNER:" "$c/owner" || rm -rf "$c"
  di "$n rc=$rc $((SECONDS - t)) s, hasta $m °C$corte"
  [ $rc != 99 ] || fin 1 "la tarjeta dio un error (Xid) en $n: no se le manda nada más"
  [ -z "$corte" ] || fin 1 "$n llegó a $m °C"
  [ $rc = 0 ] || { tail -5 "$R/$n.txt" | cut -c1-300; mal="$mal $n"; }
  return $rc
}
M=${MODELO:-$(ls "$HOME"/Downloads/*.gguf 2> /dev/null | head -1)}
modelo() { [ -f "$M" ] || { mal="$mal $1 (sin modelo: MODELO=archivo.gguf)"; return 1; }; di "modelo: ${M##*/}"; }
for m in $motores; do case $m in
muestra)
  ! en_tarjeta 60 gpu-muestra "$L" "$W/muestra/build/mi_motor" || dice gpu-muestra '^en la tarjeta: 3$'
  ! en_tarjeta 60 gpu-muestra-make "$L" "$W/muestra/mi_motor" || dice gpu-muestra-make '^en la tarjeta: 3$'
  ! en_tarjeta 60 gpu-dlopen "$L" "$W/muestra/hay_cuda" || dice gpu-dlopen '^[1-9][0-9]* tarjetas, error 0$' ;;
llama.cpp)
  ! en_tarjeta 120 gpu-llama-lista "$L" "$W/llama.cpp/build/bin/llama-bench" --list-devices || { dice gpu-llama-lista 'CUDA0'; grep -E '^ *[A-Za-z]+[0-9]*: ' "$R/gpu-llama-lista.txt" | cut -c1-160; }
  if modelo gpu-llama; then
    ! en_tarjeta 300 gpu-llama "$L" "$W/llama.cpp/build/bin/llama-completion" -m "$M" --device CUDA0 -ngl 99 -fit off -ub 256 -c 2048 -n 200 --seed 1 --temp 0 -no-cnv -v -p "$PREGUNTA" \
      || { dice gpu-llama 'offloaded [1-9]'; grep -E 'offloaded|CUDA0 model buffer|eval time' "$R/gpu-llama.txt" | cut -c1-160; }
  fi ;;
ollama)
  if modelo gpu-ollama; then
    ! en_tarjeta 600 gpu-ollama "$yo" --ollama "$M" || { grep -E '^eval rate' "$R/gpu-ollama.txt"; dice gpu-ollama-servidor 'offloaded [1-9]'; grep -oE 'offloaded [0-9/]+ layers' "$R/gpu-ollama-servidor.txt" | tail -1; }
  fi ;;
candle) ! en_tarjeta 120 gpu-candle "$L" "$W/candle/target/release/examples/cuda_basics" || { dice gpu-candle '^conv1d: '; tail -1 "$R/gpu-candle.txt"; } ;;
*) di "$m: en la tarjeta pide un modelo preparado para él; aquí solo se comprueba que compila y arranca" ;;
esac; done
[ -z "$mal" ] || fin 1 "en la tarjeta falló:$mal"
fin 0 "todo"
