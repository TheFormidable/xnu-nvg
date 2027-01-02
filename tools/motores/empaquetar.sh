#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# empaquetar.sh NOMBRE DIR_SALIDA "NOTA" ARCHIVO...: paquete reubicable de un motor ya compilado (.tar.gz), sin nada de
# NVIDIA: los binarios buscan las bibliotecas CUDA en ../cuda, que crea instalar.command en el Mac de cada uno.
# Los argumentos LICENSE=ruta van a licencias/. Lo usa .github/workflows/motores.yml (XNVG_REF = commit a instalar).
set -euo pipefail
name=$1 out=$2 note=$3; shift 3
X=$(cd "$(dirname "$0")" && pwd -P); P=$out/$name; rm -rf "$P"; mkdir -p "$P/bin" "$P/licencias"
i=0
for f in "$@"; do
  case $f in LICENSE=*) i=$((i+1)); cp "${f#LICENSE=}" "$P/licencias/$i-$(basename "$(dirname "${f#LICENSE=}")")-$(basename "$f")" ;; *) cp -a "$f" "$P/bin/" ;; esac
done
[ $i -gt 0 ] || { echo "$name: sin licencias" >&2; exit 1; }
for f in "$P"/bin/*; do
  [ -L "$f" ] && continue
  otool -l "$f" | awk '/LC_RPATH/{r=1} r&&$1=="path"{sub(/^ *path /,"");sub(/ \(offset.*/,"");print;r=0}' | sort -u | while read -r p; do
    while install_name_tool -delete_rpath "$p" "$f" 2>/dev/null; do :; done; done
  install_name_tool -add_rpath @loader_path -add_rpath @loader_path/../cuda "$f"
  codesign -f -s - "$f"
  otool -L "$f" | sed 1d | awk '{print $1}' | while read -r d; do
    case $d in /usr/lib/*|/System/*|@rpath/libcu*|@rpath/libnv*) ;;
      @rpath/*) [ -e "$P/bin/${d#@rpath/}" ] || { echo "$name: falta $d (de ${f##*/})" >&2; exit 1; } ;;
      *) echo "$name: dependencia no reubicable $d (de ${f##*/})" >&2; exit 1 ;;
    esac
  done
done
! find "$P" -name 'libcu*' -o -name 'libnv*' | grep . || { echo "$name: lleva bibliotecas CUDA/NVIDIA" >&2; exit 1; }
case $name in strata|strata-poly) "$X/girar.sh" "$P" "$name" ;; esac
sed "s/@REF@/${XNVG_REF:?}/" "$X/instalar.command" > "$P/instalar.command"; chmod +x "$P/instalar.command"
printf '%s\n\n%s\n\n%s\n' "$name para Mac Intel + GPU NVIDIA (xnu-nvg)" "$note" \
  "Requisitos: macOS 15 en Intel/AMD x86-64 con AVX2, el driver xnu-nvg instalado con memoria unificada (UVM) y las
Command Line Tools. El código es para todas las series que sirve el driver de NVIDIA (GTX 16 y RTX 20, 30, 40
y 50), pero solo se ha probado en una RTX 50. Probado en una RTX 5050. Ejecuta una vez instalar.command (descarga varios GB de LLVM y de
NVIDIA y ocupa 13 GB de disco; al hacerlo aceptas sus licencias). La primera ejecución tarda varios minutos: el driver compila los kernels." > "$P/LEEME.txt"
tar -czf "$out/$name-macos-x86_64.tar.gz" -C "$out" "$name"
echo "PAQUETE OK $out/$name-macos-x86_64.tar.gz"
