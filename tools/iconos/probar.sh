#!/bin/bash
# Regenera iconos sin caché con el NVGMetal instalado y con otro bundle, para compararlos (usa la GPU; no instala nada).
#   tools/iconos/probar.sh [BUNDLE]     por defecto build/iconfix/metal/install/NVGMetal.bundle
X=$(cd "$(dirname "$0")/../.." && pwd)
B=${1:-$X/build/iconfix/metal/install/NVGMetal.bundle}
[ -d "$B" ] || { echo "falta $B"; exit 1; }
O=$HOME/xnu-nvg-work/iconos-prueba; rm -rf "$O"; mkdir -p "$O/instalado" "$O/nuevo" "$O/bin"
xcrun clang -fobjc-arc -dynamiclib "$X/tools/iconos/swap.m" -framework Foundation -framework Metal -framework IOKit -o "$O/bin/swap.dylib" || exit 1
xcrun clang -fno-objc-arc "$X/tools/iconos/icon.m" -framework AppKit -o "$O/bin/icon" || exit 1
L=$HOME/xnu-nvg-work/.gpu-lock
mkdir "$L" 2>/dev/null || { echo "GPU ocupada: $(cat "$L/owner" 2>/dev/null)"; exit 1; }
trap 'rm -rf "$L"' EXIT; echo "iconos ($(date '+%H:%M'))" > "$L/owner"
A=("/Applications/Brave Browser.app" /System/Applications/Utilities/Terminal.app "/System/Applications/System Settings.app" /System/Applications/Calculator.app /System/Applications/Calendar.app)
echo "== instalado"; perl -e 'alarm 120; exec @ARGV' env NVG_ALT=/Library/GPUBundles/NVGMetal.bundle DYLD_INSERT_LIBRARIES="$O/bin/swap.dylib" "$O/bin/icon" "$O/instalado" "${A[@]}" 2>"$O/instalado.log"
echo "== nuevo"; perl -e 'alarm 120; exec @ARGV' env NVG_ALT="$B" DYLD_INSERT_LIBRARIES="$O/bin/swap.dylib" "$O/bin/icon" "$O/nuevo" "${A[@]}" 2>"$O/nuevo.log"
for f in instalado nuevo; do echo "$f: $(grep -c 'air2nvvm:' "$O/$f.log") rechazos de shader"; done
echo "Imágenes en $O/instalado y $O/nuevo"
