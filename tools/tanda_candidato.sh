#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# tanda_candidato.sh: everything to run after booting the candidate, in one command (docs/PROXIMO-PAQUETE.md). Isaac
# runs it, without sudo. It installs nothing. The full log goes to ~/xnu-nvg-work/tanda-candidato-<date>/.
#   the Dock menu · basic check and sound · the macOS 26 fixes · Metal 4 · curioso.sh (video, OpenGL, CUDA, screen modes, card full,
#   sound and apps) · what only a person can check
set -u
X=$(cd "$(dirname "$0")/.." && pwd -P)
O=$HOME/xnu-nvg-work/tanda-candidato-$(date +%Y%m%d-%H%M%S); mkdir -p "$O" || exit 2
L=$HOME/xnu-nvg-work/.gpu-lock
cerrar() { mkdir "$L" 2>/dev/null || { echo "  GPU ocupada: $(cat "$L/owner" 2>/dev/null). Repite cuando acabe."; return 1; }
  echo "tanda del candidato (Isaac, $(date +%H:%M))" > "$L/owner"; }
abrir() { rm -rf "$L"; trap - EXIT INT TERM HUP; }
paso() { echo; echo "######## $*"; }

paso "1/5 menú del Dock, primer clic derecho (reinicia el Dock)"
D=$HOME/xnu-nvg-work/dock-menu/prueba-tras-reinicio.sh
if [ -f "$D" ]; then bash "$D" 2>&1 | tee "$O/dock.log"; else echo "  SKIP: no está $D"; fi
echo "  bien: 0 caídas, «mapeado desde su archivo», «DockHelper sin DLSS» y menú por debajo de 3500 ms"

paso "2/5 comprobación básica"
bash "$X/tools/tras_reinicio.sh" 2>&1 | tee "$O/basica.log"
bash "$X/tools/xnvg" estado 2>&1 | tee "$O/estado.log"
echo "  líneas 'present stall': $(/usr/bin/log show --last boot --predicate 'eventMessage CONTAINS "present stall"' 2>/dev/null | grep -v 'log run' | grep -v '^Filtering' | grep -c 'present stall')"

paso "3/5 arreglos de macOS 26 (textura mip, nombres largos, MetalFX) y Metal 4"
if cerrar; then
  trap 'rm -rf "$L"' EXIT; trap 'exit 130' INT TERM HUP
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

paso "4/5 uso a fondo (~12 min): vídeo, OpenGL, CUDA, pantalla, memoria llena, sonido y apps"
OK=/Users/Shared/xnu-nvg/cuda-gpu-ok
UUID=$(kextstat -l 2>/dev/null | sed -n 's/.*com\.theformidable\.xnu-nvg\.NVGRM ([^)]*) \([0-9A-F-]*\).*/\1/p')
if [ -n "$UUID" ] && [ "$(cat $OK 2>/dev/null)" != "$UUID" ]; then
  read -r -p "CUDA usa el NVGRM cargado ($UUID). ¿Lo permites? [s/N] " r
  [ "$r" = s ] && echo "$UUID" > $OK
fi
C=(); [ -n "$UUID" ] && [ "$(cat $OK 2>/dev/null)" = "$UUID" ] && C=(--cuda)
[ ${#C[@]} = 1 ] || echo "  (sin CUDA)"
bash "$X/tools/prueba/curioso.sh" "${C[@]+"${C[@]}"}" "$O/curioso" 2>&1 | tee "$O/curioso.log"

paso "5/5 a mano (solo tú puedes verlo)"
cat <<'MANO'
  - Sonido por el monitor (debe aparecer VoodooHDA; en el paso 2 sonó un aviso).
  - Reposo y despertar: imagen y sonido.
  - Mapas: zoom y un marcador (sin cuadros de ruido, con sombra).
  - El paso 1: si no abrió el menú, da Accesibilidad a Terminal y clic derecho a mano: ¿tarda?
  - HDR en Ajustes > Pantallas.
MANO
echo "Registro: $O"
