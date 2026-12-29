#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# tanda_candidato.sh: everything to run after booting the candidate, in one command (docs/PROXIMO-PAQUETE.md). Isaac
# runs it, without sudo in front (it asks the password to turn NVMetrics' fan helper on again). The only thing it installs is the idle mode in the user's CUDA libraries (~/xnu-nvg-motores,
# with a copy of the build folder beside it). tools/vigia.sh watches temperature and fan all along and stops the tanda
# at 65 C with the fan stopped. The full log goes to ~/xnu-nvg-work/tanda-candidato-<date>/.
#   CUDA idle mode · the Dock menu · basic check and sound · the macOS 26 fixes · Metal 4 · CUDA at idle · curioso.sh
#   (video, OpenGL, CUDA, screen modes, card full, sound and apps) · what only a person can check
set -u
X=$(cd "$(dirname "$0")/.." && pwd -P)
O=$HOME/xnu-nvg-work/tanda-candidato-$(date +%Y%m%d-%H%M%S); mkdir -p "$O" || exit 2
L=$HOME/xnu-nvg-work/.gpu-lock
HELD=
cerrar() { mkdir "$L" 2>/dev/null || { echo "  GPU ocupada: $(cat "$L/owner" 2>/dev/null). Repite cuando acabe."; return 1; }
  echo "tanda del candidato (Isaac, $(date +%H:%M))" > "$L/owner"; HELD=1; }
abrir() { rm -rf "$L"; HELD=; }
paso() { echo; echo "######## $*"; }
. "$X/tools/vigia.sh"
trap '[ -z "$HELD" ] || rm -rf "$L"; vigia_fin "$O"' EXIT; trap 'exit 130' INT TERM HUP

paso "0/6 ventiladores y vigilancia de temperatura"
F=org.nvmetrics.nvg.fan
if [ -f /Library/LaunchDaemons/$F.plist ]; then
  echo "  reactivo el ayudante de ventiladores de NVMetrics (pide tu contraseña)"
  sudo launchctl enable system/$F
  launchctl print system/$F >/dev/null 2>&1 || sudo launchctl bootstrap system /Library/LaunchDaemons/$F.plist
  sleep 10
  if launchctl print system/$F 2>/dev/null | grep -q 'state = running'; then echo "  ayudante en marcha"
  else echo "  *** el ayudante de ventiladores NO arrancó: mira /Library/Logs/$F.log ***"; fi
fi
vigia_empieza "$X" "$O"
[ -z "$SINGPU" ] || echo "*** Sin pruebas de GPU (pasos 3, 4 y 5): $SINGPU ***"

paso "1/6 CUDA de tus motores con el modo reposo (solo compila; unos minutos)"
R=$HOME/xnu-nvg-motores/xnu-nvg
reposo_ok() { grep -aq CUDA_DISABLE_PERF_BOOST "$R/build/libnvg_vulkan.dylib" 2>/dev/null; }
if [ ! -e "$R/build/libcuda.dylib" ]; then echo "  SKIP: CUDA no está preparado (tools/xnvg cuda lo instala ya con el modo reposo)"
elif reposo_ok; then echo "  ya lo lleva"
elif B=$R.build-antes-$(date +%Y%m%d-%H%M%S); cp -cRp "$R/build" "$B"; then
  # NVG_BUILD_ONLY: the runtime's own NVML test dies on this Mac (SIGILL) and would stop the build half way
  if NVG_BUILD_ONLY=1 NVG_CUDA_REBUILD=1 bash "$X/tools/xnvg" cuda > "$O/cuda-prep.log" 2>&1 && reposo_ok; then
    echo "  hecho: cierra y vuelve a abrir tus motores de IA"
  elif mv "$R/build" "$B.fallido" && mv "$B" "$R/build"; then
    echo "  FALLÓ (mira $O/cuda-prep.log): CUDA queda como estaba, sin modo reposo"
  else echo "  FALLÓ y no pude devolver la copia: está en $B"; fi
else echo "  FALLÓ: no pude guardar la copia de $R/build; no toco CUDA"; fi

paso "2/6 menú del Dock, primer clic derecho (reinicia el Dock), y comprobación básica"
D=$HOME/xnu-nvg-work/dock-menu/prueba-tras-reinicio.sh
if [ -f "$D" ]; then bash "$D" 2>&1 | tee "$O/dock.log"; else echo "  SKIP: no está $D"; fi
echo "  bien: 0 caídas, «mapeado desde su archivo», «DockHelper sin DLSS» y menú por debajo de 3500 ms"
bash "$X/tools/tras_reinicio.sh" 2>&1 | tee "$O/basica.log"
bash "$X/tools/xnvg" estado 2>&1 | tee "$O/estado.log"
echo "  líneas 'present stall': $(/usr/bin/log show --last boot --predicate 'eventMessage CONTAINS "present stall"' 2>/dev/null | grep -v 'log run' | grep -v '^Filtering' | grep -c 'present stall')"

paso "3/6 arreglos de macOS 26 (textura mip, nombres largos, MetalFX) y Metal 4"
if [ -z "$SINGPU" ] && cerrar; then
  if xcrun clang -fobjc-arc "$X/metal/frontal/tools/nvgmetal_tahoe.m" -framework Foundation -framework Metal -framework IOKit -o "$O/tahoe"; then
    perl -e 'alarm 90; exec @ARGV' "$O/tahoe" /Library/GPUBundles/NVGMetal.bundle > "$O/tahoe.log" 2>&1
    grep -E '^(PASS|FAIL|NVGMETAL_TAHOE)' "$O/tahoe.log" | cut -c1-160
  fi
  M=$HOME/xnu-nvg-work/metal4/out/nvgmetal_metal4
  if [ -x "$M" ]; then
    (cd "$(dirname "$M")/.." && perl -e 'alarm 60; exec @ARGV' "$M" > "$O/metal4.log" 2>&1)
    grep -E '^section|NVGMETAL_METAL4' "$O/metal4.log"
  else echo "  SKIP Metal 4: no está $M"; fi
  abrir
fi

paso "4/6 CUDA en reposo: con un programa CUDA abierto y parado la GPU debe bajar (~2 min)"
C=()
if [ -z "$SINGPU" ]; then
  OK=/Users/Shared/xnu-nvg/cuda-gpu-ok
  UUID=$(kextstat -l 2>/dev/null | sed -n 's/.*com\.theformidable\.xnu-nvg\.NVGRM ([^)]*) \([0-9A-F-]*\).*/\1/p')
  if [ -n "$UUID" ] && [ "$(cat $OK 2>/dev/null)" != "$UUID" ]; then
    read -r -p "CUDA usa el NVGRM cargado ($UUID). ¿Lo permites? [s/N] " r
    case "$r" in [sS]*) echo "$UUID" > $OK || echo "  no pude escribir $OK";; esac   # «sis»: lo tecleado antes sin Intro
  fi
  if [ -n "$UUID" ] && [ "$(cat $OK 2>/dev/null)" = "$UUID" ] && [ -e "$R/build/libcuda.dylib" ]; then
    C=(--cuda)
    NVG_CUDA_BUILD=$R/build bash "$X/tools/reposo/reposo.sh" 2>&1 | tee "$O/reposo.log"
  else echo "  SKIP (sin CUDA)"; fi
fi

paso "5/6 uso a fondo (~12 min): vídeo, OpenGL, CUDA, pantalla, memoria llena, sonido y apps"
[ -z "$SINGPU" ] && bash "$X/tools/prueba/curioso.sh" "${C[@]+"${C[@]}"}" "$O/curioso" 2>&1 | tee "$O/curioso.log"

paso "6/6 a mano (solo tú puedes verlo)"
cat <<'MANO'
  - Sonido por el monitor (debe aparecer VoodooHDA; en el paso 2 sonó un aviso).
  - Reposo y despertar: imagen y sonido.
  - Mapas: zoom y un marcador (sin cuadros de ruido, con sombra).
  - El menú del Dock: si no abrió solo, da Accesibilidad a Terminal y clic derecho a mano: ¿tarda?
  - HDR en Ajustes > Pantallas.
  - NVMetrics se prueba con su propia versión (no va en este paquete).
MANO
echo "Registro: $O (temperatura y ventilador: ventiladores.out)"
