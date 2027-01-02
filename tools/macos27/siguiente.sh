#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# siguiente.sh: the one command for every start on macOS 27 with Anathema (also `xnvg anathema`). Anathema takes one
# kext per trial and keeps it only in the start that tries it; our kexts do nothing without xnvg=1, so they are kept
# one by one in ordinary starts (with picture) and then ONE start with xnvg=1 tests the whole stack (xargs-try.txt:
# the start after it is back without xnvg=1). Each run: keep the kext on trial, put the next one on trial, or, when all
# are kept, install the automatic log collection and arm the xnvg=1 start (auto.sh).
#   sh siguiente.sh          then restart, and run it again after the restart
#   sh siguiente.sh KEXT     a newer build of KEXT (e.g. NVGAccelerator) on trial, in a start with xnvg=1
# The kexts come from XNVG_KEXTS (the installed package's, set by xnvg anathema), or else from the newest lite package
# in Downloads, unpacked into ./kexts.
set -u
die() { echo "ALTO: $*" >&2; exit 1; }
cd "$(dirname "$0")" || exit 1
ALL="XnuNvgRM NVGDisplay NVGFramebuffer NVGAccelerator"
AD=$(command -v anathema-driver || ls /usr/local/bin/anathema-driver /Library/Anathema/anathema-driver 2>/dev/null | head -1)
[ -n "$AD" ] || die "no encuentro anathema-driver"
F=${1:-}
[ -z "$F" ] || case " $ALL " in *" $F "*) ;; *) die "kext desconocido: $F (uno de: $ALL)";; esac
kext() {   # NAME: the path of NAME.kext to put on trial
  if [ -n "${XNVG_KEXTS:-}" ]; then find "$XNVG_KEXTS" -type d -name "$1.kext" -prune 2>/dev/null | head -1; return; fi
  if [ ! -d "kexts/$1.kext" ] || [ -n "$F" ]; then
    P=$(ls -t "$HOME"/Downloads/xnu-nvg-cand*-lite*.pkg 2>/dev/null | head -1)
    Z=$(ls -t "$HOME"/Downloads/xnu-nvg-cand*-lite*.zip 2>/dev/null | head -1)
    if [ -n "$Z" ] && { [ -z "$P" ] || [ "$Z" -nt "$P" ]; }; then P=""; fi
    T=$(mktemp -d /tmp/xnvg27.XXXXXX) || die tmp
    if [ -z "$P" ] && [ -n "$Z" ]; then ditto -x -k "$Z" "$T/zip" && P=$(ls "$T"/zip/*.pkg | head -1); fi
    [ -n "$P" ] || die "no está el paquete lite en Descargas"
    echo "paquete: ${P##*/}" >&2
    pkgutil --expand-full "$P" "$T/pkg" >/dev/null || die "no pude abrir $P"
    mkdir -p kexts
    for n in $ALL; do
      d=$(find "$T/pkg" -type d -name "$n.kext" -path '*/payload/*' -prune | head -1)
      [ -n "$d" ] && rm -rf "kexts/$n.kext" && ditto "$d" "kexts/$n.kext"
    done
    rm -rf "$T"
  fi
  [ -d "kexts/$1.kext" ] && echo "$PWD/kexts/$1.kext"
}
try() {   # NAME
  k=$(kext "$1"); [ -n "$k" ] && [ -d "$k" ] || die "no encuentro $1.kext en el paquete"
  [ "$1" = XnuNvgRM ] && [ ! -d "/Library/Application Support/xnu-nvg/firmware" ] && die "falta el firmware: instala antes el paquete (sudo xnvg instalar)"
  /usr/libexec/PlistBuddy -c 'Print :CFBundleVersion' "$k/Contents/Info.plist" 2>/dev/null | sed "s/^/versión de $1: /"
  echo "Anathema te explica $1 y pregunta si probarlo: responde y"
  "$AD" try "$k" || die "anathema-driver no aceptó $1 (copia aquí lo que dijo)"
}
S=$("$AD" list 2>&1)
# 1. the kext this start tries: keep it
for k in $ALL; do
  if printf '%s\n' "$S" | grep -q "^$k .*being tried now"; then
    echo "conservando $k (pide tu contraseña; sin xnvg=1 no hace nada)"; "$AD" keep "$k" || die "keep $k falló"
    S=$("$AD" list 2>&1)
  fi
done
# 2. a newer build of one kext: on trial in a start with xnvg=1 (probar-xnvg.sh keeps nothing else)
if [ -n "$F" ]; then
  try "$F"
  D="/Library/Application Support/xnu-nvg/macos27"
  [ ! -f "$D/registros.sh" ] || { echo "actualizando la recogida automática (pide tu contraseña)"; sudo cp ./registros.sh "$D/registros.sh"; }
  sh ./probar-xnvg.sh || die "no pude preparar el arranque con xnvg=1"
  echo "LISTO: reinicia. A los 4 minutos la recogida automática deja su .tgz en /Users/Shared/xnvg-registros."
  exit 0
fi
# 3. the next one that Anathema does not have yet
for k in $ALL; do
  printf '%s\n' "$S" | grep -q "^$k " && continue
  try "$k"
  echo "LISTO ($k a prueba, sin xnvg=1: arranque normal con imagen). Reinicia y vuelve a ejecutar lo mismo."
  exit 0
done
# 4. all kept: the test start
echo "los cuatro kexts están en Anathema; preparo el arranque de prueba con xnvg=1"
sh ./auto.sh
