#!/bin/bash
# Brillo del monitor por DDC/CI. No reinicia ni instala.  brillo.sh [ver]
. "$(dirname "$0")/comun.sh"
mkdir -p "$HOME/xnu-nvg-work/bin" || die "no puedo crear $HOME/xnu-nvg-work/bin"
BIN=$HOME/xnu-nvg-work/bin/brillo
xcrun clang -Wall -o "$BIN" "$R/tools/pruebas/brillo.c" -framework IOKit -framework CoreFoundation || die "no compila"
[ "${1:-}" = ver ] && { "$BIN" ver; exit; }
cerrojo brillo
carpeta brillo
"$BIN" 2>&1 | tee "$O/brillo.txt"
read -r -p "¿Viste cambiar el brillo? " a; echo "respuesta: $a" >> "$O/brillo.txt"
