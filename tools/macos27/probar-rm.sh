#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# probar-rm.sh: first step of acceleration on macOS 27 with Anathema. It prepares XnuNvgRM (the kext that starts the
# GPU through NVIDIA's RM) for ONE start through Anathema's own driver manager (`anathema-driver try`): the start
# after that is back to the current one, whatever happens. Nothing else changes: the kext and the GSP firmware come
# from the lite package in Downloads (the firmware from NVIDIA's .run, as the installer does), and goes to
# /Library/Application Support/xnu-nvg/firmware, where XnuNvgRM looks for it.
#   sh probar-rm.sh            then restart; after logging in: sh registros.sh anterior
set -u
die() { echo "ALTO: $*" >&2; exit 1; }
AD=$(command -v anathema-driver || ls /usr/local/bin/anathema-driver /Library/Anathema/anathema-driver 2>/dev/null | head -1)
[ -n "$AD" ] || die "no encuentro anathema-driver (hace falta Anathema 0.1.3 o más nuevo)"
# the lite package (GitHub Actions artifact, in Downloads, zipped or not): XnuNvgRM.kext from its payload, the GSP
# firmware from NVIDIA's own .run through the package's tools/nvidia.sh (curl and shasum only, no Xcode, no Python)
D="$HOME/Downloads"
Z=$(ls -t "$D"/xnu-nvg-cand*-lite*.zip 2>/dev/null | head -1)
P=$(ls -t "$D"/xnu-nvg-cand*-lite*.pkg "$D"/xnu-nvg-cand*-lite*/*.pkg 2>/dev/null | head -1)
T=$(mktemp -d /tmp/xnvg27.XXXXXX) || die "sin carpeta temporal"
if [ -z "$P" ] && [ -n "$Z" ]; then ditto -x -k "$Z" "$T/zip" && P=$(ls "$T"/zip/*.pkg | head -1); fi
[ -n "$P" ] || die "no está el paquete lite en Descargas: bájalo de GitHub (enlace en el chat) y repite"
echo "paquete: $P"
pkgutil --expand-full "$P" "$T/pkg" >/dev/null || die "no pude abrir el paquete"
R=$(find "$T/pkg" -type f -path '*/tools/nvidia.sh' | head -1); R=${R%/tools/nvidia.sh}
PL=$(find "$T/pkg" -type f -name NVIDIA.sha256 -path '*/payload/*' | head -1); PL=${PL%/NVIDIA.sha256}
K=$(find "$T/pkg" -type d -name XnuNvgRM.kext | head -1)
[ -n "$R" ] && [ -n "$PL" ] && [ -n "$K" ] || die "el paquete no tiene lo esperado (nvidia.sh, payload, XnuNvgRM.kext)"
echo "(pide tu contraseña) firmware de NVIDIA: descarga del .run oficial (unos 400 MB) y comprobación de su SHA-256"
(cd "$R" && sudo bash tools/nvidia.sh poner "$PL") || die "no se pudo poner lo de NVIDIA"
F=$(ls -d "$PL"/firmware 2>/dev/null) || die "no salió el firmware"
/usr/libexec/PlistBuddy -c 'Print :CFBundleVersion' "$K/Contents/Info.plist" 2>/dev/null | sed 's/^/XnuNvgRM versión /'
ditto "$K" "$T/XnuNvgRM.kext" || die "no pude copiar el kext"
echo "firmware a /Library/Application Support/xnu-nvg/firmware (pide tu contraseña)"
sudo mkdir -p "/Library/Application Support/xnu-nvg" && sudo ditto "$F" "/Library/Application Support/xnu-nvg/firmware" || die "no pude copiar el firmware"
echo "Ahora Anathema te explica el driver y pregunta si probarlo: responde que sí."
"$AD" try "$T/XnuNvgRM.kext" || die "anathema-driver no lo aceptó (copia aquí lo que dijo)"
"$AD" list
echo "LISTO: reinicia. Si la pantalla se queda negra, espera 3 minutos y apaga con el botón: el siguiente arranque vuelve solo al actual."
echo "Al entrar (con o sin éxito): sh /tmp/registros.sh anterior"
