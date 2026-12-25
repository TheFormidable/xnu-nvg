#!/bin/bash
# HDR por software hasta que pulses Enter (máximo 5 min). No reinicia ni instala.  hdr.sh [ver]
. "$(dirname "$0")/comun.sh"
mkdir -p "$HOME/xnu-nvg-work/bin" || die "no puedo crear $HOME/xnu-nvg-work/bin"
BIN=$HOME/xnu-nvg-work/bin/hdr
xcrun clang -Wall -o "$BIN" "$R/tools/pruebas/hdr.c" -framework CoreGraphics || die "no compila"
[ "${1:-}" = ver ] && { "$BIN" ver; exit; }
cerrojo hdr
carpeta hdr
echo "Guarda tu trabajo. El HDR queda encendido hasta que pulses Enter (máximo 5 minutos). Si la imagen no vuelve, apaga con el botón: al arrancar queda como antes."
read -r -p "Enter para seguir, Ctrl+C para salir. " _ || exit 0
"$BIN" 2>&1 | tee "$O/hdr.txt"
read -r -p "¿Cambió la imagen o el monitor avisó de HDR? " a; echo "respuesta: $a" >> "$O/hdr.txt"
