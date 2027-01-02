#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# actualizar.sh: put a newer build of one of our kexts on trial on macOS 27 with Anathema, in a start with xnvg=1.
#   sh actualizar.sh [KEXT]      KEXT: NVGAccelerator (default), NVGFramebuffer, NVGDisplay or XnuNvgRM
# It takes the newest lite package in Downloads (.pkg or .zip), puts KEXT from it on trial (anathema-driver try: one
# start, in place of the kept one of the same name), updates the automatic log collection and writes
# \anathema\xargs-try.txt with xnvg=1 (one start). The start after the trial is back on the kept kexts without xnvg=1.
# If the trial start works: anathema-driver keep KEXT, in that same start.
set -u
die() { echo "ALTO: $*" >&2; exit 1; }
K=${1:-NVGAccelerator}
case $K in NVGAccelerator|NVGFramebuffer|NVGDisplay|XnuNvgRM) ;; *) die "kext desconocido: $K";; esac
here=$(cd "$(dirname "$0")" && pwd); cd "$here" || exit 1
AD=$(command -v anathema-driver || ls /usr/local/bin/anathema-driver /Library/Anathema/anathema-driver 2>/dev/null | head -1)
[ -n "$AD" ] || die "no encuentro anathema-driver"
P=$(ls -t "$HOME"/Downloads/xnu-nvg-cand*-lite*.pkg 2>/dev/null | head -1)
Z=$(ls -t "$HOME"/Downloads/xnu-nvg-cand*-lite*.zip 2>/dev/null | head -1)
if [ -n "$Z" ] && { [ -z "$P" ] || [ "$Z" -nt "$P" ]; }; then P=""; fi
T=$(mktemp -d /tmp/xnvg27.XXXXXX) || die tmp
[ -z "$P" ] && [ -n "$Z" ] && { ditto -x -k "$Z" "$T/zip" && P=$(ls "$T"/zip/*.pkg | head -1); }
[ -n "$P" ] || die "no está el paquete lite en Descargas"
echo "paquete: ${P##*/}"
pkgutil --expand-full "$P" "$T/pkg" >/dev/null || die "no pude abrir ${P##*/}"
d=$(find "$T/pkg" -type d -name "$K.kext" -path '*/payload/*' | head -1)
[ -n "$d" ] || die "el paquete no trae $K.kext"
mkdir -p kexts-nuevos && rm -rf "kexts-nuevos/$K.kext" && ditto "$d" "kexts-nuevos/$K.kext" || die "no pude copiar $K.kext"
rm -rf "$T"
/usr/libexec/PlistBuddy -c 'Print :CFBundleVersion' "kexts-nuevos/$K.kext/Contents/Info.plist" 2>/dev/null | sed "s/^/versión de $K: /"
D="/Library/Application Support/xnu-nvg/macos27"
if [ -f "$D/registros.sh" ] && [ -f ./registros.sh ]; then
  echo "actualizando la recogida automática (pide tu contraseña)"; sudo cp ./registros.sh "$D/registros.sh" || die "no pude copiar registros.sh"
fi
echo "Anathema te explica $K y pregunta si probarlo: responde y"
"$AD" try "$here/kexts-nuevos/$K.kext" || die "anathema-driver no aceptó $K (copia aquí lo que dijo)"
# one start with xnvg=1, without keeping anything (probar-xnvg.sh keeps XnuNvgRM only when it is the one on trial)
sh ./probar-xnvg.sh || die "no pude preparar el arranque con xnvg=1"
echo "LISTO: reinicia. A los 4 minutos la recogida automática deja su .tgz en /Users/Shared/xnvg-registros."
