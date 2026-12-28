#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# tools/tanda/63-recuperacion.sh OUT: GPU recovery is armed in WindowServer this boot (docs/B5-PRUEBA-ESCRITORIO.md, step 1).
# Read only: no fault is provoked, no sudo. An installed NVGMetal that logs the line (the release: armed by default) and did
# not is a FAIL; an older one, recovery turned off or a log that no longer holds the boot is a SKIP.
set -u
. "$(dirname "$0")/lib-ioreg.sh"
q="MTL Recuperación armada en el escritorio"
env_txt=${NVG_ENV_TXT:-/Users/Shared/xnu-nvg/env.txt}
bin=${NVG_MTL_BIN:-/Library/GPUBundles/NVGMetal.bundle/Contents/MacOS/NVGMetal}
if grep -q '^NVG_RECOVER=0' "$env_txt" 2>/dev/null; then echo "CHECK SKIP $q — desactivada en env.txt (xnvg ajustes recuperacion si)"; exit 0; fi
# WindowServer creates its device as the Mac boots: only the first minutes are read
l=$(earlyboot 'process == "WindowServer" AND eventMessage CONTAINS "recovery after a GPU fault"' | tail -1); echo "$l" > "$R/recuperacion.txt"
forced=; ! grep -q '^NVG_RECOVER=' "$env_txt" 2>/dev/null || forced=" (la pone env.txt: el valor por defecto no queda probado)"
case $l in
  *armed*) echo "CHECK PASS $q — $(echo "$l" | sed 's/.*NVGMetal: //' | cut -c1-160)$forced" ;;
  "") if ! grep -aq 'recovery after a GPU fault' "$bin" 2>/dev/null; then echo "CHECK SKIP $q — el NVGMetal instalado es anterior al que la activa y la anota"
      elif [ -z "$(earlyboot 'process == "WindowServer"' | head -1)" ]; then echo "CHECK SKIP $q — el registro ya no guarda el arranque; reiniciar y repetir"
      else echo "CHECK FAIL $q — WindowServer arrancó sin armarla (sin línea en el registro del arranque)"; fi ;;
  *) echo "CHECK FAIL $q — $(echo "$l" | sed 's/.*NVGMetal: //' | cut -c1-200)" ;;
esac
