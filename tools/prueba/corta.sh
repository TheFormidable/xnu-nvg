#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# tools/prueba/corta.sh [OUT]: the quick test (about 5 min), for any user ("sudo xnvg comprobar" runs it). No sudo, nothing
# compiled on a package install, no apps opened; the screen sleeps 5 s. One "CHECK PASS|FAIL|SKIP ..." line per check,
# last line "RESULTADO: ..."; exit 0 = TODO BIEN, 1 = a FAIL, 3 = the GPU is in use. Results in ~/xnvg-prueba.
set -u
. "$(dirname "$0")/comun.sh"
O=${1:-$BASE/corta-$(date +%Y%m%d-%H%M%S)}; mkdir -p "$O" || exit 2
hay_driver || { echo "CHECK FAIL PRUEBA driver — XnuNvgRM no está cargado (¿arrancaste desde la USB con F12?)"; echo "RESULTADO: 1 FALLOS"; exit 1; }
cerrojo || exit 3
trap soltar EXIT
binarios || { echo "CHECK FAIL PRUEBA sondas — no se pudieron preparar"; echo "RESULTADO: 1 FALLOS"; exit 1; }
# no screenshot of the desktop from a user's Mac (it needs a permission, and the picture is private)
export NVG_TANDA_SIN_CAPTURA=1
echo "Prueba corta: unos 5 minutos. La pantalla se apagará 5 segundos. Resultados: $O"
bash "$TANDA/run.sh" "$O" ${NVG_CORTA_PARTES:-10 20 30 40 45 46 47 48 49 50 60 62 63 80}
