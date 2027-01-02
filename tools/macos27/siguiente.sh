#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# siguiente.sh: the one command for every start on macOS 27 with Anathema. Anathema takes one kext per trial and
# keeps it only in the start that tries it; our kexts do nothing without xnvg=1, so they are kept one by one in
# ordinary starts (with picture) and then ONE start with xnvg=1 tests the whole stack (xargs-try.txt: the start
# after it is back without xnvg=1). Each run: keep the kext on trial, put the next one on trial, or, when all are
# kept, install the automatic log collection and arm the xnvg=1 start (auto.sh).
#   sh siguiente.sh        then restart, and run it again after the restart
set -u
die() { echo "ALTO: $*" >&2; exit 1; }
cd "$(dirname "$0")" || exit 1
AD=$(command -v anathema-driver || ls /usr/local/bin/anathema-driver /Library/Anathema/anathema-driver 2>/dev/null | head -1)
[ -n "$AD" ] || die "no encuentro anathema-driver"
S=$("$AD" list 2>&1)
# 1. the kext this start tries: keep it
for k in XnuNvgRM NVGDisplay NVGFramebuffer NVGAccelerator; do
  if printf '%s\n' "$S" | grep -q "^$k .*being tried now"; then
    echo "conservando $k (pide tu contraseña; sin xnvg=1 no hace nada)"; "$AD" keep "$k" || die "keep $k falló"
    S=$("$AD" list 2>&1)
  fi
done
# 2. the next one that Anathema does not have yet
for k in XnuNvgRM NVGDisplay NVGFramebuffer NVGAccelerator; do
  printf '%s\n' "$S" | grep -q "^$k " && continue
  if [ ! -d "kexts/$k.kext" ]; then
    P=$(ls -t "$HOME"/Downloads/xnu-nvg-cand*-lite*.pkg 2>/dev/null | head -1)
    Z=$(ls -t "$HOME"/Downloads/xnu-nvg-cand*-lite*.zip 2>/dev/null | head -1)
    T=$(mktemp -d /tmp/xnvg27.XXXXXX) || die tmp
    if [ -z "$P" ] && [ -n "$Z" ]; then ditto -x -k "$Z" "$T/zip" && P=$(ls "$T"/zip/*.pkg | head -1); fi
    [ -n "$P" ] || die "no está el paquete lite en Descargas"
    pkgutil --expand-full "$P" "$T/pkg" >/dev/null || die "no pude abrir $P"
    mkdir -p kexts
    for n in XnuNvgRM NVGDisplay NVGFramebuffer NVGAccelerator; do
      d=$(find "$T/pkg" -type d -name "$n.kext" -path '*/payload/*' | head -1); [ -n "$d" ] && ditto "$d" "kexts/$n.kext"
    done
    rm -rf "$T"
  fi
  [ -d "kexts/$k.kext" ] || die "el paquete no trae $k.kext"
  [ "$k" = XnuNvgRM ] && [ ! -d "/Library/Application Support/xnu-nvg/firmware" ] && die "falta el firmware: ejecuta antes probar-rm.sh"
  echo "Anathema te explica $k y pregunta si probarlo: responde y"
  "$AD" try "$PWD/kexts/$k.kext" || die "anathema-driver no aceptó $k (copia aquí lo que dijo)"
  echo "LISTO ($k a prueba, sin xnvg=1: arranque normal con imagen). Reinicia y vuelve a ejecutar: sh ~/xnvg27/siguiente.sh"
  exit 0
done
# 3. all kept: the test start
echo "los cuatro kexts están en Anathema; preparo el arranque de prueba con xnvg=1"
sh ./auto.sh
