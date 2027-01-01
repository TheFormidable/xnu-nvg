#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# cuda-sistema.sh: pone CUDA donde cualquier programa o compilación la busca sin configurar nada, y la quita.
#   cuda-sistema.sh poner ÁRBOL    ÁRBOL es el toolkit que prepara tools/xnvg-cuda (…/vendor-local/cuda-sdk)
#   cuda-sistema.sh quitar         todo lo nuestro
#   cuda-sistema.sh volver         lo mismo, y deja los enlaces que ponía xnvg antes de que hubiera este script, si estaban
#   cuda-sistema.sh estado         0 si está entera y al día con su árbol; si no, 1 y qué falta
# Lo que abre un programa se copia al sistema, a /Library/GPUBundles/xnu-nvg-cuda, junto al resto del driver. Así sirve a cualquier
# usuario del Mac, aunque se borre el árbol, y a las apps que macOS aísla (las de la App Store): pueden leer ahí, y no en la
# carpeta de una persona. En APFS la copia no ocupa más disco. Lo demás son enlaces:
#   /usr/local/cuda                      el toolkit, en el sitio de siempre en Linux: CMake, los Makefile y los programas miran ahí.
#                                        Su lib es la de la copia; el compilador y las cabeceras, los del árbol
#   /usr/local/bin/nvidia-smi            el estado de la tarjeta
#   /usr/local/lib/libX.*                cada librería, donde la busca el enlazador de Apple y donde la buscan Python y los programas
#                                        de antes de macOS 13 que la piden por su nombre; con los nombres de macOS y los de Linux
#                                        (libcudart.12.dylib, libcudart.so.12)
# Y /etc/paths.d/xnu-nvg-cuda pone /usr/local/cuda/bin en el PATH de cada Terminal nueva, para nvcc. En /usr/local/bin no se pone:
# CMake (find_package(CUDA)), muchos Makefile y Python buscan el toolkit a partir de donde está nvcc, y lo buscarían en /usr/local.
# Cada librería de la copia lleva escrito dónde está (/usr/local/cuda/lib/libcudart.12.dylib): es lo que apunta el programa que se
# enlaza con ella, y por eso no hace falta un rpath. El árbol queda como estaba, y por su propia ruta se usa como antes.
# Lo que ya haya con uno de esos nombres y no sea nuestro no se toca: se dice y se deja. Si /usr/local/cuda es de otro, no se
# pone nada. NVG_CUDA_PREFIX cambia /usr/local (la copia va entonces dentro). Pide la contraseña (sudo) una vez, y solo si no se
# puede escribir ahí.
set -uo pipefail
yo=$(cd "$(dirname "$0")" && pwd -P)/$(basename "$0"); P=${NVG_CUDA_PREFIX:-/usr/local}
L=$P/xnu-nvg-cuda; T=$P/paths.d/xnu-nvg-cuda; [ "$P" != /usr/local ] || { L=/Library/GPUBundles/xnu-nvg-cuda; T=/etc/paths.d/xnu-nvg-cuda; }
uso() { sed -n '4,7p' "$yo" | sed 's/^# *//'; exit 2; }
puesto() {   # el árbol nuestro al que lleva /usr/local/cuda: hoy, una carpeta de enlaces; antes, un enlace
  local a; if [ -L "$P/cuda" ]; then a=$(readlink "$P/cuda"); else a=$(readlink "$P/cuda/bin") || return 1; a=${a%/bin}; fi
  case $a in */cuda-sdk) echo "$a" ;; *) false ;; esac
}
es_de_antes() { case $(readlink "$1") in */xnu-nvg*/build/*) ;; *) false ;; esac; }   # uno de los cinco de entonces
nuestro() {   # el enlace, de bin o de lib, es de los que pone este script, o de aquellos
  [ -L "$1" ] || return 1
  case $(readlink "$1") in "$P/cuda/"*) ;; *) es_de_antes "$1" ;; esac
}
enlaces() {   # NOMBRE DESTINO de cada enlace, con las librerías de la carpeta $1 y el árbol $2. NOMBRE, relativo a $P
  local f b n v
  for f in "$2"/*; do b=${f##*/}; case $b in lib|lib64|nvg-antes|nvg-llvm) ;; *) echo "cuda/$b $f" ;; esac; done
  echo "cuda/lib $L/lib"; echo "cuda/lib64 $L/lib"
  [ ! -x "$2/bin/nvidia-smi" ] || echo "bin/nvidia-smi $P/cuda/bin/nvidia-smi"
  for f in "$1"/lib*.[0-9]*.dylib; do
    [ -e "$f" ] || continue
    f=${f##*/}; b=${f%.dylib}; v=${b##*.}; n=${b%.*}
    case $n in
    libnvptxcompiler) ;;                                 # solo la usa bin/ptxas
    libOpenCL) echo "lib/$n.so.$v $P/cuda/lib/$f" ;;     # macOS tiene su OpenCL: la nuestra, solo por su nombre de Linux
    *) for b in "$n.dylib" "$n.$v.dylib" "$n.so" "$n.so.$v"; do echo "lib/$b $P/cuda/lib/$f"; done ;;
    esac
  done
}
sobrantes() {   # los enlaces nuestros que hay y no están en la lista $1
  local f; local -a c=()
  for f in "$P"/lib/lib* "$P/bin/nvcc" "$P/bin/nvidia-smi"; do ! nuestro "$f" || c+=("$f"); done
  if puesto > /dev/null; then if [ -L "$P/cuda" ]; then c+=("$P/cuda"); else for f in "$P"/cuda/*; do [ ! -L "$f" ] || c+=("$f"); done; fi; fi
  for f in ${c[@]+"${c[@]}"}; do grep -q "^${f#"$P/"} " <<< "$1" || echo "$f"; done
}
quitar_enlaces() { local f; while read -r f; do [ -z "$f" ] || rm -f "$f" || return 1; done <<< "$(sobrantes "$1")"; }   # los que no están en la lista $1
en_path() { [ "$(cat "$T" 2>/dev/null)" = "$P/cuda/bin" ]; }
compilado() { local b; b=$(readlink "$1/lib/libcudart.dylib") && echo "${b%/*}"; }   # la carpeta build/ con la que se montó el árbol $1
sello() {   # cambia con cualquier cambio en lo que se copia del árbol $1 (los .manifest llevan el SHA-256 de cada librería de NVIDIA)
  local b; export LC_ALL=C; b=$(compilado "$1") && cd "$b" && { echo "$P"; cksum lib* ./*.manifest nvg-cuda-libs; ls "$1/lib" ../vendor-local/*.*; } 2>/dev/null | cksum
}
I=${NVG_CUDA_ID_PREFIX:-$P}   # where the libraries say they are (a package is made elsewhere than it is installed)
clonar() { cp -cR "$@" 2>/dev/null || cp -R "$@"; }
copiar() {   # del árbol $1 a $L: sus librerías (lib), nuestro cargador (runtime) y los ficheros de NVIDIA, donde el cargador los busca
  local N=$L.nueva b n m f v; local -a c=(); b=$(compilado "$1") || return 1
  rm -rf "$N"; mkdir -p "$N/runtime" && clonar "$1/lib" "$N/" || return 1
  for f in "$b"/lib* "$b"/*.manifest "$b/nvg-cuda-libs"; do [ -d "$f" ] || c+=("$f"); done
  clonar "${c[@]}" "$N/runtime/" || return 1
  for f in "$N"/lib/*; do case $(readlink "$f") in /*) ln -sfn "../runtime/${f##*/}" "$f" || return 1 ;; esac; done
  for v in "$b"/nvg-closure-*.manifest; do
    v=${v##*/nvg-closure-}; v=vendor-local/${v%.manifest}; [ -d "$b/../$v" ] || continue
    c=(); for f in "$b/../$v"/*; do [ -d "$f" ] || c+=("$f"); done   # sus carpetas son las librerías de 32 bits y el firmware de la tarjeta
    mkdir -p "$N/$v" && clonar "${c[@]}" "$N/$v/" || return 1
  done
  while read -r n m; do
    f=$N/runtime/lib$n.dylib; [ -e "$f" ] || continue
    install_name_tool -id "$I/cuda/lib/lib$n.$m.dylib" "$f" 2>/dev/null && codesign -f -s - "$f" 2>/dev/null || { echo "CUDA: no se pudo preparar ${f##*/}" >&2; return 1; }
  done < "$b/nvg-cuda-libs"
  (sello "$1") > "$N/sello" && { [ "$(id -u)" != 0 ] || chown -R 0:0 "$N"; } && chmod -R u+rwX,go+rX,go-w "$N" || return 1
  rm -rf "$L.vieja"; [ ! -e "$L" ] || mv "$L" "$L.vieja" || return 1
  mv "$N" "$L" || { mv "$L.vieja" "$L"; return 1; }
  rm -rf "$L.vieja"
}
con_permiso() {   # si no se puede escribir, otra vez esta orden con sudo
  local d=$L; until d=$(dirname "$d"); [ -e "$d" ]; do :; done
  for d in "$d" "$P" "$P/bin" "$P/lib" "$P/cuda" "${T%/*}"; do
    if [ -e "$d" ] && [ ! -L "$d" ] && [ ! -w "$d" ] && [ "$(id -u)" != 0 ]; then
      echo "CUDA: $P y ${L%/*} son del sistema; hace falta tu contraseña para poner o quitar CUDA"
      sudo /usr/bin/env NVG_CUDA_PREFIX="$P" /bin/bash "$yo" "$@"; exit $?
    fi
  done
}
enlazar() {   # ÁRBOL LISTA: los enlaces de /usr/local y el PATH
  quitar_enlaces "$2" && mkdir -p "$P/bin" "$P/lib" "$P/cuda" "${T%/*}" && echo "$P/cuda/bin" > "$T" && chmod 644 "$T" || { echo "CUDA: no se pudo escribir en $P" >&2; exit 1; }
  local e d
  while read -r e d; do
    if [ -e "$P/$e" ] || [ -L "$P/$e" ]; then case $e in cuda/*) ;; *) nuestro "$P/$e" || continue ;; esac; fi
    ln -sfn "$d" "$P/$e" || exit 1
  done <<< "$2"
}
ajeno() { { [ -e "$P/cuda" ] || [ -L "$P/cuda" ]; } && ! puesto > /dev/null; }
case "${1:-}" in
empaquetar)   # ÁRBOL DEST: lo compilado, sin nada de NVIDIA, para poner CUDA en un Mac sin Command Line Tools (poner-hecho)
  A=$(cd "${2:-/nada}" 2>/dev/null && pwd -P) || uso; [ -n "${3:-}" ] && [ -x "$A/bin/nvidia-smi" ] || uso
  L=$3; I=${NVG_CUDA_ID_PREFIX:-/usr/local}
  copiar "$A" || exit 1
  rm -f "$L/runtime/libnvg_ngx_probe.so" "$L/runtime"/nvg-optional-ngxprobe.manifest*   # statically links NVIDIA's DLSS SDK: never distributed
  # what neither NVIDIA's .run nor tools/cuda-toolkit.sh gives back: DLSS (NVGMetal's, not CUDA's), our own files and signed twins
  for f in "$L"/vendor-local/*/libnvidia-ngx-dlss* "$L"/vendor-local/*/libnvg_* "$L"/vendor-local/*/*.nvgx "$L"/vendor-local/*/*.json; do
    { [ -e "$f" ] || [ -L "$f" ]; } || continue
    for m in "$L"/runtime/nvg-optional-*.manifest; do
      [ -f "$m" ] && awk -v n="${f##*/}" '$1 == "M" && $3 == n { f = 1 } END { exit !f }' "$m" && rm -f "$m" "$m.json"
    done; rm -f "$f"
  done
  (cd "$L" && find vendor-local -type f -exec shasum -a 256 {} + > NVIDIA.sha256 && find vendor-local -type l | while IFS= read -r f; do echo "$f $(readlink "$f")"; done > NVIDIA.links) || exit 1
  mkdir -p "$L/cuda-sdk/bin" && cp "$A/bin/nvidia-smi" "$L/cuda-sdk/bin/" && rm -f "$L/sello" || exit 1
  if [ "${NVG_CUDA_CON_NVIDIA:-0}" = 1 ]; then find "$L/vendor-local" -type l -delete; else rm -rf "$L/vendor-local"; fi   # the links are in NVIDIA.links
  echo "CUDA compilada en $L ($(du -sh "$L" | cut -f1))" ;;
poner-hecho)   # PAQUETE VENDOR: lo empaquetado más los ficheros de NVIDIA ya reunidos en VENDOR/vendor-local
  H=${2:-}; V=${3:-}; [ -d "$H/runtime" ] && [ -d "$V/vendor-local" ] || uso
  if ajeno; then echo "CUDA: ya hay otro CUDA en $P/cuda y no es nuestro: no se toca ni se pone nada" >&2; exit 3; fi
  con_permiso poner-hecho "$H" "$V"
  rm -rf "$L.nueva" && mkdir -p "$L.nueva" && clonar "$H/lib" "$H/runtime" "$H/cuda-sdk" "$V/vendor-local" "$L.nueva/" && : > "$L.nueva/hecho" || { rm -rf "$L.nueva"; exit 1; }
  { [ "$(id -u)" != 0 ] || chown -R 0:0 "$L.nueva"; } && chmod -R u+rwX,go+rX,go-w "$L.nueva" && rm -rf "$L" && mv "$L.nueva" "$L" || exit 1
  A=$L/cuda-sdk; enlazar "$A" "$(enlaces "$L/lib" "$A")"
  echo "CUDA a la vista de cualquier programa: $P/cuda (para compilar programas CUDA: Command Line Tools y xnvg cuda)" ;;
poner)
  A=$(cd "${2:-/nada}" 2>/dev/null && pwd -P) || uso
  { [ "${A##*/}" = cuda-sdk ] && [ -x "$A/bin/nvcc" ] && [ -e "$A/lib/libcudart.dylib" ]; } || { echo "CUDA: $A no es un toolkit preparado con tools/xnvg-cuda setup" >&2; exit 2; }
  if ajeno; then echo "CUDA: ya hay otro CUDA en $P/cuda y no es nuestro: no se toca ni se pone nada. Para usar el de xnu-nvg, muévelo tú y repite" >&2; exit 3; fi
  lista=$(enlaces "$A/lib" "$A"); copia=; [ "$(cat "$L/sello" 2>/dev/null)" = "$(sello "$A")" ] || copia=1
  falta=$(while read -r e d; do [ "$(readlink "$P/$e")" = "$d" ] || echo "$e"; done <<< "$lista")
  if [ -n "$copia$falta$(sobrantes "$lista")" ] || ! en_path; then
    con_permiso poner "$A"
    [ -z "$copia" ] || copiar "$A" || { rm -rf "$L.nueva"; echo "CUDA: no se pudieron poner las librerías en $L. Lo que había sigue igual" >&2; exit 1; }
    [ -e "$A/nvg-antes" ] || for f in "$P"/lib/lib*; do if [ -L "$f" ] && es_de_antes "$f"; then echo "${f#"$P/"} $(readlink "$f")"; fi; done > "$A/nvg-antes"
    enlazar "$A" "$lista"
  fi
  while read -r e d; do case $e in cuda/*) ;; *) nuestro "$P/$e" || echo "CUDA: $P/$e ya existía y no es nuestro: se deja como está" ;; esac; done <<< "$lista"
  [ ! -e "$P/bin/nvcc" ] || echo "CUDA: en $P/bin/nvcc hay otro, que no es nuestro y va antes en el PATH. El de xnu-nvg es $P/cuda/bin/nvcc"
  echo "CUDA a la vista de cualquier programa: $P/cuda, las librerías en $P/lib, nvidia-smi en $P/bin, y nvcc en cada ventana de Terminal que abras desde ahora" ;;
quitar|volver)
  A=$(puesto) || A=
  if [ -z "$A" ] && [ "$1" = volver ]; then exit 0; fi   # no está puesto: lo que hay es lo de antes
  [ -n "$(sobrantes "")" ] || [ -e "$L" ] || [ -e "$T" ] || exit 0
  con_permiso "$1"
  quitar_enlaces "" && rm -rf "$L" "$L.nueva" "$L.vieja" "$T" || exit 1
  rmdir "${L%/*}" 2>/dev/null   # si la hizo este script y no hay nada más
  [ -n "$A" ] || exit 0
  [ ! -d "$P/cuda" ] || rmdir "$P/cuda" 2>/dev/null || echo "CUDA: en $P/cuda queda algo que no es nuestro: se deja"
  [ "$1" != volver ] || [ ! -r "$A/nvg-antes" ] || while read -r e d; do ln -sfn "$d" "$P/$e"; done < "$A/nvg-antes"
  rm -f "$A/nvg-antes" ;;
estado)
  A=$(puesto) || { echo "CUDA no está a la vista de los programas (en $P/cuda): xnvg cuda"; exit 1; }
  [ -r "$L/sello" ] || [ -e "$L/hecho" ] || { echo "CUDA: faltan sus librerías en $L: xnvg cuda"; exit 1; }
  [ -x "$A/bin/nvcc" ] || [ -e "$L/hecho" ] || { echo "CUDA: los programas la encuentran, pero no se puede compilar: falta $A/bin/nvcc. Para prepararlo otra vez: xnvg cuda"; exit 1; }
  mal=0
  while read -r e d; do
    [ "$(readlink "$P/$e")" != "$d" ] || continue
    if { [ -e "$P/$e" ] || [ -L "$P/$e" ]; } && ! nuestro "$P/$e"; then echo "CUDA: $P/$e no es nuestro (se respeta)"; else echo "CUDA: falta $P/$e: xnvg cuda"; mal=1; fi
  done <<< "$(enlaces "$L/lib" "$A")"
  en_path || { echo "CUDA: falta $T, que pone nvcc en el PATH: xnvg cuda"; mal=1; }
  [ $mal = 0 ] || exit 1
  [ -e "$L/hecho" ] || [ "$(cat "$L/sello")" = "$(sello "$A")" ] || { echo "CUDA: hay librerías más nuevas, ya compiladas y sin poner: ${A%/vendor-local/cuda-sdk}/tools/xnvg-cuda instalar"; exit 1; }
  echo "CUDA a la vista de cualquier programa: $P/cuda ($A)" ;;
*) uso ;;
esac
