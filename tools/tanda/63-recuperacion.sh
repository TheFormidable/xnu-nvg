#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# tools/tanda/63-recuperacion.sh OUT: GPU recovery is armed in WindowServer this boot (docs/B5-PRUEBA-ESCRITORIO.md, step 1).
# Read only: no fault is provoked, no sudo. A boot without the line (reinicio35 or before) or with it off is a SKIP.
set -u
. "$(dirname "$0")/lib-ioreg.sh"
q="MTL Recuperación armada en el escritorio"
env_txt=${NVG_ENV_TXT:-/Users/Shared/xnu-nvg/env.txt}
if grep -q '^NVG_RECOVER=0' "$env_txt" 2>/dev/null; then echo "CHECK SKIP $q — desactivada en env.txt (xnvg ajustes recuperacion auto)"; exit 0; fi
l=$(lastboot 'process == "WindowServer" AND eventMessage CONTAINS "recovery after a GPU fault"' | tail -1); echo "$l" > "$R/recuperacion.txt"
case $l in
  *armed*) echo "CHECK PASS $q — $(echo "$l" | sed 's/.*NVGMetal: //' | cut -c1-160)" ;;
  "") echo "CHECK SKIP $q — sin línea en este arranque (paquete anterior al que la activa)" ;;
  *) echo "CHECK FAIL $q — $(echo "$l" | sed 's/.*NVGMetal: //' | cut -c1-200)" ;;
esac
