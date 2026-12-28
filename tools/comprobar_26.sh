#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# tools/comprobar_26.sh [vuelta]: one command on macOS 26, run by Isaac (no sudo in front), OpenCore stick plugged in.
#   1st run: builds cand2 from this checkout, installs it with HDR (cand1 is the way back) and restarts after Enter.
#   2nd run, once booted: fans, icon cache, what failed in the last tanda, refused shaders.
#   vuelta: back to cand1, without HDR.
set -u
[ "$(id -u)" != 0 ] || { echo "sin sudo delante: el guion lo pide"; exit 2; }
X=$(cd "$(dirname "$0")/.." && pwd -P); cd "$X" || exit 2
W=$HOME/xnu-nvg-work; M=$W/comprobar26.instalado
MTL=nvgmetal/NVGMetal.bundle/Contents/MacOS/NVGMetal
die() { echo; echo "FALLÓ: $*. Pega las últimas líneas."; exit 1; }
if [ "${1:-}" = vuelta ]; then rm -f "$M"; exec tools/reinicio.sh instalar cand2 cand1 vuelta; fi
BOOT=$(sysctl -n kern.boottime | sed 's/^{ sec = \([0-9]*\).*/\1/')

if [ ! -f "$M" ] || [ "$(stat -f %m "$M")" -ge "$BOOT" ]; then
  C=build/cand2-usb; H=$(git rev-parse HEAD)
  if [ "$(cat "$C/COMMIT" 2>/dev/null)" != "$H" ]; then
    echo "== Compilando cand2 (no lo cortes)"
    tools/reinicio.sh compilar cand2 cand1 9b9dabc1f || die "compilar cand2"
    echo "$H" > "$C/COMMIT"
  fi
  rm -f "$W/simplehda.antes"   # "vuelta" must leave SimpleHDA as cand1 has it now
  touch "$M"
  exec tools/reinicio.sh instalar cand2 cand1 hdr
fi

cmp -s "build/cand2-usb/$MTL" /Library/GPUBundles/NVGMetal.bundle/Contents/MacOS/NVGMetal \
  || die "lo instalado no es cand2 (para instalarlo de nuevo: rm $M y repite)"
sudo -v || die "sin sudo"
F=org.nvmetrics.nvg.fan
if [ -f /Library/LaunchDaemons/$F.plist ]; then
  sudo launchctl enable system/$F
  sudo launchctl bootstrap system /Library/LaunchDaemons/$F.plist 2>/dev/null
  echo "== Ayudante de ventiladores activado"
fi
echo "== Borrando la caché de iconos (se reinician Dock y Finder)"
sudo find /private/var/folders \( -name com.apple.iconservicesagent -o -name com.apple.iconservices \
  -o -name com.apple.dock.iconcache \) -prune -exec rm -rf {} + 2>/dev/null
killall iconservicesagent Dock Finder 2>/dev/null
echo "== Repitiendo lo que falló en la última tanda (unos minutos)"
bash tools/prueba/curioso.sh --solo-fallos
bash tools/refused_shaders.sh recoger "$W/refused-26.tgz"
echo
echo "A ojo: 1) icono de Brave (¿se ve el león?)  2) clic derecho en una app del Dock (¿menú con fondo"
echo "desenfocado? ¿tarda?)  3) Ajustes > Pantallas (¿sale HDR?). Captura: Mayús+Cmd+3."
if [ -f tools/pruebas/menu_dock.sh ]; then
  echo; read -r -p "Ahora se mide el menú del Dock (mueve el ratón solo; no lo toques). Enter para empezar " _
  sh tools/pruebas/menu_dock.sh || echo "OJO: la medida del menú falló (mira arriba)"
fi
