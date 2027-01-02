#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# probar-rm.sh: first step of acceleration on macOS 27 with Anathema. It prepares XnuNvgRM (the kext that starts the
# GPU through NVIDIA's RM) for ONE start through Anathema's own driver manager (`anathema-driver try`): the start
# after that is back to the current one, whatever happens. Nothing else changes: the kext and the GSP firmware come
# from the Tahoe installation on the same computer (volume "os - Datos", read only), the firmware is copied to
# /Library/Application Support/xnu-nvg/firmware, where XnuNvgRM looks for it.
#   sh probar-rm.sh            then restart; after logging in: sh registros.sh anterior
set -u
die() { echo "ALTO: $*" >&2; exit 1; }
AD=$(command -v anathema-driver || ls /usr/local/bin/anathema-driver /Library/Anathema/anathema-driver 2>/dev/null | head -1)
[ -n "$AD" ] || die "no encuentro anathema-driver (hace falta Anathema 0.1.3 o más nuevo)"
# the Tahoe data volume ("os - Datos", mounted read only if it is not) and, in it, the newest XnuNvgRM.kext and firmware
[ -d "/Volumes/os - Datos/Library" ] || diskutil mount readOnly "os - Datos" >/dev/null 2>&1
src="/Volumes/os - Datos"; [ -d "$src/Library" ] || die "no puedo montar el volumen «os - Datos» de Tahoe"
echo "buscando XnuNvgRM.kext en $src (un minuto)"
K=$(find "$src/Library/Extensions" "$src/Library/Application Support/xnu-nvg" "$src/Library/Apple/System/Library/Extensions" \
      "$src/Users"/*/xnu-nvg-work "$src/Users"/*/xnu-nvg "$src/Users"/*/Desktop -maxdepth 6 -type d -name XnuNvgRM.kext 2>/dev/null \
      | while IFS= read -r k; do printf '%s\t%s\n' "$(stat -f %m "$k/Contents/Info.plist" 2>/dev/null || echo 0)" "$k"; done | sort -rn | head -1 | cut -f2-)
F="$src/Library/Application Support/xnu-nvg/firmware"
[ -n "$K" ] && [ -d "$K" ] || die "no encuentro XnuNvgRM.kext en $src: pega aquí la salida de  ls \"$src/Library/Extensions\""
[ -d "$F" ] || die "no está $F"
echo "kext: $K"
echo "de: $src"; /usr/libexec/PlistBuddy -c 'Print :CFBundleVersion' "$K/Contents/Info.plist" 2>/dev/null | sed 's/^/XnuNvgRM versión /'
T=$(mktemp -d /tmp/xnvg27.XXXXXX) || die "sin carpeta temporal"
ditto "$K" "$T/XnuNvgRM.kext" || die "no pude copiar el kext"
echo "firmware a /Library/Application Support/xnu-nvg/firmware (pide tu contraseña)"
sudo mkdir -p "/Library/Application Support/xnu-nvg" && sudo ditto "$F" "/Library/Application Support/xnu-nvg/firmware" || die "no pude copiar el firmware"
echo "Ahora Anathema te explica el driver y pregunta si probarlo: responde que sí."
"$AD" try "$T/XnuNvgRM.kext" || die "anathema-driver no lo aceptó (copia aquí lo que dijo)"
"$AD" list
echo "LISTO: reinicia. Si la pantalla se queda negra, espera 3 minutos y apaga con el botón: el siguiente arranque vuelve solo al actual."
echo "Al entrar (con o sin éxito): sh /tmp/registros.sh anterior"
