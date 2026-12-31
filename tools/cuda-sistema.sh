#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# cuda-sistema.sh: pone CUDA donde cualquier programa o compilación la busca sin configurar nada, y la quita.
#   cuda-sistema.sh poner ÁRBOL    ÁRBOL es el toolkit que prepara tools/xnvg-cuda (…/vendor-local/cuda-sdk)
#   cuda-sistema.sh quitar         todo lo nuestro
#   cuda-sistema.sh volver         lo mismo, y deja los enlaces que ponía xnvg antes de que hubiera este script, si estaban
#   cuda-sistema.sh estado         0 si está entera; si no, 1 y qué falta
# Son solo enlaces, y todos llevan a uno:
#   /usr/local/cuda                      el toolkit, en el sitio de siempre en Linux: CMake, los Makefile y los programas miran ahí
#   /usr/local/bin/nvcc, nvidia-smi      el compilador y el estado de la tarjeta, en el PATH de cualquier Mac
#   /usr/local/lib/libX.*                cada librería, donde la busca el enlazador de Apple y donde la buscan Python y los programas
#                                        de antes de macOS 13 que la piden por su nombre; con los nombres de macOS y los de Linux
#                                        (libcudart.12.dylib, libcudart.so.12)
# Lo que ya haya con uno de esos nombres y no sea nuestro no se toca: se dice y se deja. Si /usr/local/cuda es de otro, no se
# pone nada. NVG_CUDA_PREFIX cambia /usr/local. Pide la contraseña (sudo) una vez, y solo si no se puede escribir ahí.
set -uo pipefail
yo=$(cd "$(dirname "$0")" && pwd -P)/$(basename "$0"); P=${NVG_CUDA_PREFIX:-/usr/local}
uso() { sed -n '4,7p' "$yo" | sed 's/^# *//'; exit 2; }
es_de_antes() { case $(readlink "$1") in */xnu-nvg*/build/*) ;; *) false ;; esac; }   # uno de los cinco de entonces
arbol_nuestro() { case $1 in */cuda-sdk) ;; *) false ;; esac; }
nuestro() {   # el enlace es de los que pone este script, o de aquellos
  [ -L "$1" ] || return 1
  case $(readlink "$1") in "$P/cuda/"*) ;; *) es_de_antes "$1" ;; esac
}
nombres() {   # NOMBRE DESTINO de cada enlace para el árbol $1, relativos a $P
  local f b n v
  for b in nvcc nvidia-smi; do [ ! -x "$1/bin/$b" ] || echo "bin/$b cuda/bin/$b"; done
  for f in "$1"/lib/lib*.[0-9]*.dylib; do
    [ -e "$f" ] || continue
    f=${f##*/}; b=${f%.dylib}; v=${b##*.}; n=${b%.*}
    case $n in
    libnvptxcompiler) ;;                              # solo la usa bin/ptxas
    libOpenCL) echo "lib/$n.so.$v cuda/lib/$f" ;;     # macOS tiene su OpenCL: la nuestra, solo por su nombre de Linux
    *) for b in "$n.dylib" "$n.$v.dylib" "$n.so" "$n.so.$v"; do echo "lib/$b cuda/lib/$f"; done ;;
    esac
  done
}
con_permiso() {   # si no se puede escribir, otra vez esta orden con sudo
  local d
  for d in "$P" "$P/bin" "$P/lib"; do
    if [ -e "$d" ] && [ ! -w "$d" ] && [ "$(id -u)" != 0 ]; then
      echo "CUDA: $P es del sistema; hace falta tu contraseña para poner o quitar los enlaces"
      sudo /usr/bin/env NVG_CUDA_PREFIX="$P" /bin/bash "$yo" "$@"; exit $?
    fi
  done
}
quitar_enlaces() {   # los nuestros que no estén en la lista $1
  local f
  for f in "$P"/lib/lib* "$P/bin/nvcc" "$P/bin/nvidia-smi"; do
    if nuestro "$f" && ! grep -q "^${f#"$P/"} " <<< "$1"; then rm -f "$f" || return 1; fi
  done
}
case "${1:-}" in
poner)
  A=$(cd "${2:-/nada}" 2>/dev/null && pwd -P) || uso
  { arbol_nuestro "$A" && [ -x "$A/bin/nvcc" ] && [ -e "$A/lib/libcudart.dylib" ]; } || { echo "CUDA: $A no es un toolkit preparado con tools/xnvg-cuda setup" >&2; exit 2; }
  if [ -e "$P/cuda" ] || [ -L "$P/cuda" ]; then
    { [ -L "$P/cuda" ] && arbol_nuestro "$(readlink "$P/cuda")"; } || { echo "CUDA: ya hay otro CUDA en $P/cuda y no es nuestro: no se toca ni se pone nada. Para usar el de xnu-nvg, muévelo tú y repite" >&2; exit 3; }
  fi
  lista=$(nombres "$A"); falta=
  while read -r e d; do [ "$(readlink "$P/$e" 2>/dev/null)" = "$P/$d" ] || falta=1; done <<< "$lista"
  sobra=$(for f in "$P"/lib/lib*; do if nuestro "$f" && ! grep -q "^${f#"$P/"} " <<< "$lista"; then echo 1; fi; done)
  if [ "$(readlink "$P/cuda" 2>/dev/null)" != "$A" ] || [ -n "$falta$sobra" ]; then
    con_permiso poner "$A"
    [ -e "$A/nvg-antes" ] || for f in "$P"/lib/lib*; do if [ -L "$f" ] && es_de_antes "$f"; then echo "${f#"$P/"} $(readlink "$f")"; fi; done > "$A/nvg-antes"
    mkdir -p "$P/bin" "$P/lib" && ln -sfn "$A" "$P/cuda" && quitar_enlaces "$lista" || { echo "CUDA: no se pudo escribir en $P" >&2; exit 1; }
    while read -r e d; do
      if [ -e "$P/$e" ] || [ -L "$P/$e" ]; then nuestro "$P/$e" || continue; fi
      ln -sfn "$P/$d" "$P/$e" || exit 1
    done <<< "$lista"
  fi
  while read -r e d; do nuestro "$P/$e" || echo "CUDA: $P/$e ya existía y no es nuestro: se deja como está"; done <<< "$lista"
  echo "CUDA a la vista de cualquier programa: $P/cuda, nvcc y nvidia-smi en $P/bin, y las librerías en $P/lib" ;;
quitar|volver)
  hay=; for f in "$P"/lib/lib* "$P/bin/nvcc" "$P/bin/nvidia-smi"; do ! nuestro "$f" || hay=1; done
  if [ ! -L "$P/cuda" ] && [ "$1" = volver ]; then exit 0; fi   # no está puesto: lo que hay es lo de antes
  mio=; { [ -L "$P/cuda" ] && arbol_nuestro "$(readlink "$P/cuda")"; } && mio=1
  [ -n "$hay$mio" ] || exit 0
  con_permiso "$1"
  quitar_enlaces "" || exit 1
  [ -n "$mio" ] || exit 0
  A=$(readlink "$P/cuda"); rm -f "$P/cuda" || exit 1
  [ "$1" != volver ] || [ ! -r "$A/nvg-antes" ] || while read -r e d; do ln -sfn "$d" "$P/$e"; done < "$A/nvg-antes"
  rm -f "$A/nvg-antes" ;;
estado)
  { [ -L "$P/cuda" ] && arbol_nuestro "$(readlink "$P/cuda")"; } || { echo "CUDA no está a la vista de los programas (en $P/cuda): xnvg cuda"; exit 1; }
  A=$(readlink "$P/cuda"); [ -x "$A/bin/nvcc" ] || { echo "CUDA: $P/cuda lleva a $A, que no está entero: xnvg cuda"; exit 1; }
  lista=$(nombres "$A"); mal=0
  while read -r e d; do
    if nuestro "$P/$e"; then :
    elif [ -e "$P/$e" ] || [ -L "$P/$e" ]; then echo "CUDA: $P/$e no es nuestro (se respeta)"
    else echo "CUDA: falta $P/$e: xnvg cuda"; mal=1; fi
  done <<< "$lista"
  [ $mal = 0 ] || exit 1
  echo "CUDA a la vista de cualquier programa: $P/cuda ($A)" ;;
*) uso ;;
esac
