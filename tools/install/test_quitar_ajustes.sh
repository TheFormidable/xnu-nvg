#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# "xnvg quitar" and "xnvg ajustes" on a simulated Mac: /Library and /usr/local moved to a temp folder, stub installers.
set -u
X=$(cd "$(dirname "$0")/../.." && pwd -P); T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
B=$T/bin; P=$T/pkg; L=$T/Library; S="$L/Application Support/xnu-nvg"; H=$T/home
mkdir -p "$B" "$P/tools" "$P/metal/install" "$P/gl/gld/nvggl" "$P/kernel/accel/kext" "$P/kernel/nvgfb/mac" "$P/kernel/k1" "$H/xnu-nvg-motores/xnu-nvg"
mk() { printf '#!/bin/sh\n%s\n' "$2" > "$1"; chmod +x "$1"; }
mk "$B/id" '[ "$1" = -u ] && { echo 0; exit; }; [ "$1" = -un ] && { echo me; exit; }; exec /usr/bin/id "$@"'
mk "$B/diskutil" 'case "$1" in list) [ -n "$NOUSB" ] || echo "   1:  EFI EFI  200 MB  disk2s1";; info) echo "   Mount Point:  '"$T"'/usb"; echo "   Protocol:  USB";; esac'
for f in tools/cuda-sistema.sh metal/install/nvgmetal_install.sh gl/gld/nvggl/nvggl_install.sh tools/vulkan-apps.sh kernel/accel/kext/install_auxkc.sh kernel/nvgfb/mac/aux_nvgfb.sh kernel/k1/k1_usb.sh metal/install/nvgmetal_safari.sh; do
  printf '#!/bin/bash\necho "%s $*" >> "%s/log"; [ ! -f "%s/fail-%s" ]\n' "${f##*/}" "$T" "$T" "${f##*/}" > "$P/$f"; chmod +x "$P/$f"; done
sed -e "s#^PATH=.*#PATH=$B:/usr/bin:/bin#" -e "s#\([\" =]\)/Library#\1$L#g" -e "s#/usr/local/bin#$T/localbin#g" \
    -e "s#^UH=.*#UH=$H#" "$X/tools/xnvg" > "$P/tools/xnvg"
E=$T/env.txt; run() { XNVG_ENV=$E NOUSB=${NOUSB:-} bash "$P/tools/xnvg" "$@" </dev/null > "$T/out" 2>&1; }
n=0; f=0; ok() { n=$((n+1)); if eval "$2"; then echo "ok   $1"; else f=$((f+1)); echo "FAIL $1"; sed 's/^/     /' "$T/out" | tail -8; fi; }
echo "NVG_OTRA=1" > "$E"
run ajustes fps 60; ok "fps se guarda y conserva lo demás" 'grep -qx NVG_FPS_LIMIT=60 "$E" && grep -qx NVG_OTRA=1 "$E"'
run ajustes fps "Juego=144,*=0"; ok "fps por app" 'grep -qx "NVG_FPS_LIMIT=Juego=144,\*=0" "$E" && [ "$(grep -c FPS "$E")" = 1 ]'
run ajustes fps 5; r=$?; ok "fps fuera de rango se rechaza" '[ $r != 0 ] && grep -q "Juego=144" "$E"'
run ajustes; ok "la recuperación viene activada" 'grep -q "recuperacion *si" "$T/out" && ! grep -q RECOVER "$E"'
run ajustes metal4 no; run ajustes; ok "metal4 no lo apaga" 'grep -q "metal4 *no" "$T/out" && grep -qx NVG_METAL4=0 "$E"'
run ajustes metal4 si; ok "metal4 si vuelve al valor por defecto" '! grep -q METAL4 "$E"'
run ajustes recuperacion no; run ajustes; ok "recuperacion no la apaga" 'grep -q "recuperacion *no" "$T/out" && grep -qx NVG_RECOVER=0 "$E"'
run ajustes recuperacion si; ok "recuperacion si vuelve al valor por defecto" '! grep -q RECOVER "$E"'
run ajustes raytracing no; run ajustes
ok "la lista dice los valores" 'grep -q "raytracing *no" "$T/out" && grep -q "recuperacion *si" "$T/out" && grep -q "registro-caidas *no" "$T/out"'
run ajustes raytracing auto; ok "auto borra la línea" '! grep -q RAYTRACING "$E"'
run ajustes defecto; ok "defecto quita todo (con copia)" '[ ! -f "$E" ] && [ -f "$E.antes-normal" ]'
mkdir -p "$L/Extensions/NVGAccelerator.kext" "$L/GPUBundles/NVGGL.bundle" "$S/firmware" "$S/tandas" "$T/usb/EFI/OC"; : > "$L/GPUBundles/libnvg_vkapps.dylib"
: > "$T/usb/EFI/OC/config.plist"; : > "$T/usb/EFI/OC/xnvg-profile.txt"; echo nuevo > "$T/usb/EFI/OC/config.plist"; echo antes > "$T/usb/EFI/OC/config.plist.antes-b2"
echo dir=x > "$S/instalado.txt"; echo NVG_X=1 > "$E"; : > "$T/log"
run quitar; r=$?
ok "quitar: rc 0" '[ $r = 0 ]'
ok "quitar llama a cada desinstalador presente" '(for x in "cuda-sistema.sh quitar" "nvgmetal_install.sh uninstall" "nvggl_install.sh uninstall" "vulkan-apps.sh --remove" "install_auxkc.sh remove" "k1_usb.sh uvm" "nvgmetal_safari.sh remove"; do grep -q "^$x" "$T/log" || exit 1; done)'
ok "quitar no toca el NVGFramebuffer que no está" '! grep -q aux_nvgfb "$T/log"'
ok "quitar deja la USB como antes" 'grep -qx antes "$T/usb/EFI/OC/config.plist"'
ok "quitar borra firmware, copias y ajustes; CUDA se queda sin preguntar" '[ ! -d "$S/firmware" ] && [ ! -d "$S/tandas" ] && [ ! -f "$E" ] && [ -d "$H/xnu-nvg-motores/xnu-nvg" ] && [ -f "$S/instalado.txt.quitado" ]'
XNVG_BORRAR_CUDA=si run quitar; ok "XNVG_BORRAR_CUDA=si borra CUDA" '[ ! -d "$H/xnu-nvg-motores/xnu-nvg" ]'
mkdir -p "$S/firmware" "$T/localbin"; : > "$T/localbin/xnvg"
NOUSB=1 run quitar; r=$?; ok "sin la USB lo dice y falla" '[ $r != 0 ] && grep -q "no veo OpenCore" "$T/out"'
ok "quitar a medias deja xnvg y el firmware para repetir" '[ -e "$T/localbin/xnvg" ] && [ -d "$S/firmware" ]'
mk "$B/scutil" 'echo PC-de-Ana'
mk "$B/ioreg" 'echo "  \"IOPlatformSerialNumber\" = \"C02SERIE123\""'
mk "$B/system_profiler" 'echo "  Display Serial Number: ZZ991"; echo "  host PC-de-Ana serie C02SERIE123 en /Users/me/x mac aa:bb:cc:dd:ee:ff ip 192.168.1.20 version 620.85.02"'
mkdir -p "$H/Desktop"; run informe; r=$?; I=$(ls "$H"/Desktop/xnvg-informe-*.txt 2>/dev/null | head -1)
ok "informe: se escribe en el Escritorio" '[ $r = 0 ] && [ -s "$I" ] && grep -q "===== estado" "$I"'
ok "informe: sin serie, equipo, usuario, MAC ni IP (y conserva la versión)" '! grep -qE "C02SERIE123|PC-de-Ana|ZZ991|/Users/me|aa:bb:cc|192\.168" "$I" && grep -q "620\.85\.02" "$I"'
echo "TEST_QUITAR_AJUSTES $([ $f = 0 ] && echo PASS || echo FAIL) $((n-f))/$n"; [ $f = 0 ]
