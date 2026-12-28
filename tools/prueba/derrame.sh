#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# tools/prueba/derrame.sh [OUT]: why did textures, render and tile read wrong data with the card full? Each probe 5 times
# in three modes, with no other load: alone; images forced to system memory; the same fill, images kept in VRAM.
set -u
. "$(dirname "$0")/comun.sh"
hay_driver || { echo "XnuNvgRM no está cargado"; exit 1; }
O=${1:-$BASE/derrame-$(date +%Y%m%d-%H%M%S)}; mkdir -p "$O" || exit 2; O=$(cd "$O" && pwd)
cerrojo || exit 3
F=; llenar_fin() { [ -z "$F" ] || { kill "$F" 2>/dev/null; wait "$F" 2>/dev/null; }; F=; }
trap 'llenar_fin; soltar' EXIT; trap 'exit 130' INT TERM HUP
binarios || exit 2
llenar() {
  NVG_DURA_VRAM=60 NVG_VRAM_GATE=0 perl -e 'alarm 540; exec @ARGV' "$PRUEBA/cargas/10-vram.sh" "$O" > "$O/llenado.txt" 2>&1 & F=$!
  sleep 15
}
x0=$(xid)
for modo in solo derrame vram; do
  for n in 22-metal-texturas 20-metal-render 24-metal-tile; do
    bien=0; mal=0
    for i in 1 2 3 4 5; do
      f=$O/$modo-$n-$i.txt
      case $modo in
        solo)    "$PRUEBA/cargas/$n.sh" "$O" > "$f" 2>&1 ;;
        derrame) llenar; NVG_VRAM_HEADROOM_MB=100000 "$PRUEBA/cargas/$n.sh" "$O" > "$f" 2>&1 ;;
        vram)    llenar; NVG_VRAM_GATE=0 "$PRUEBA/cargas/$n.sh" "$O" > "$f" 2>&1 ;;
      esac
      if [ $? = 0 ]; then bien=$((bien + 1)); else mal=$((mal + 1)); fi
      llenar_fin
    done
    echo "$modo $n: $bien bien, $mal mal; derramadas: $(cat "$O/$modo-$n"-*.txt | grep -c SPILLED); $(grep -h ' FAIL' "$O/$modo-$n"-*.txt | head -2 | tr '\n' ';' | cut -c1-150)" | tee -a "$O/resumen.txt"
  done
done
echo "Xid: ${x0:-0} -> $(xid)" | tee -a "$O/resumen.txt"
echo "Resultados: $O/resumen.txt"
