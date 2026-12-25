#!/bin/bash
# tools/cupti-prueba.sh: one GPU run, for a person at the Terminal, that says whether CUPTI 12.9.79 gives no records on
# this card because it does not support it, and whether CUPTI 13.0.85 does (docs/CUDA-UVM.md, "CUPTI"; on the RTX 5050
# it is so). Two passes. Each one prepares the tree with that CUPTI (tools/xnvg-cuda setup, which fetches it: 13 MB the
# first time, and builds its module again) and runs the probe of tools/cuda-libs-prueba.sh, which waits for the shared
# GPU lock and stops at an Xid:
#   antes     CUPTI 12.9.79 (NVG_TOOLKIT_CUPTI=12). The probe asks CUPTI whether it supports the card: "this card
#             supported 0" is the cause.
#   despues   CUPTI 13.0.85, the one a setup leaves.
# Outputs in k1-results/cupti13. The traces hold paths of this Mac; resumen.txt is the part without them.
# The tree is left with the CUPTI that passed, and with 12.9.79 if neither did. Run it with nothing else of this clone
# running: each pass builds the loader again.
set -u
X=$(cd "$(dirname "$0")/.." && pwd); K=k1-results/cupti13; O=$X/$K; rm -rf "$O"; mkdir -p "$O"
R=$O/resumen.txt; : > "$R"; di() { echo "$*" | tee -a "$R"; }
monta() {  # monta NOMBRE 12|13 [VARIABLE=VALOR]: the tree with that CUPTI
  echo "== $1: preparando el árbol con CUPTI $2 (unos minutos)"
  env NVG_TOOLKIT_CUPTI=$2 ${3:+"$3"} "$X/tools/xnvg-cuda" setup > "$O/$1-setup.txt" 2>&1 && return 0
  di "$1: no se pudo preparar el árbol con CUPTI $2: $(grep -E 'FALLO|no se pudo|REFUSED|rror' "$O/$1-setup.txt" | tail -1 | cut -c1-160)"; return 1
}
sonda() {  # sonda NOMBRE: the probe. Leaves in $es: pasa | tarjeta (this CUPTI does not support the card) | otra
  echo "== $1: la sonda en la tarjeta"
  rm -rf "$X/k1-results/cuda-libs2"; "$X/tools/cuda-libs-prueba.sh" cupti > "$O/$1-prueba.txt" 2>&1
  [ -d "$X/k1-results/cuda-libs2" ] && mv "$X/k1-results/cuda-libs2" "$O/$1"
  local f=$O/$1/cupti.txt
  [ -r "$f" ] || { di "$1: la sonda no llegó a correr: $(tail -1 "$O/$1-prueba.txt" | cut -c1-160)"; exit 1; }
  grep -E '^(CUPTI|CUDA_LIBS) ' "$f" | cut -c1-200 | sed "s/^/$1: /" | tee -a "$R"
  [ ! -s "$O/$1/xid.txt" ] || { di "$1: la tarjeta apuntó un error (Xid): paro aquí, sin repetir nada"; exit 1; }
  if grep -q '^CUDA_LIBS cupti PASS' "$f"; then es=pasa
  elif grep -q 'this card supported 0 (rc 0)' "$f"; then es=tarjeta
  else es=otra; fi
}
# The loader is built again for the first pass too (the second builds it anyway, for the module's manifest): both
# passes then run on a loader made from the same sources, this clone's, and differ in the CUPTI alone.
di "xnu-nvg $(git -C "$X" rev-parse --short HEAD 2>/dev/null || echo "sin git")"
monta antes 12 NVG_CUDA_REBUILD=1 || exit 1
sonda antes; antes=$es
if [ $antes = pasa ]; then di "RESULTADO: CUPTI 12.9.79 funciona en esta tarjeta; no hace falta otra. El árbol queda con ella."; exit 0; fi
monta despues 13 || { monta vuelta 12; exit 1; }
sonda despues; despues=$es
case $antes/$despues in
tarjeta/pasa) di "RESULTADO: confirmado. CUPTI 12.9.79 no admite esta tarjeta y CUPTI 13.0.85 funciona. El árbol queda con la 13.0.85." ;;
otra/pasa) di "RESULTADO: CUPTI 13.0.85 funciona. La 12.9.79 falla sin decir que no admite la tarjeta (sus líneas, arriba). El árbol queda con la 13.0.85." ;;
tarjeta/tarjeta) di "RESULTADO: ninguna de las dos versiones de CUPTI admite esta tarjeta." ;;
tarjeta/otra) di "RESULTADO: la causa está confirmada (CUPTI 12.9.79 no admite esta tarjeta), pero CUPTI 13.0.85, que sí la admite, falla por otra razón: mirar $K/despues/cupti.txt." ;;
*) di "RESULTADO: la versión de CUPTI no es la causa: la 12.9.79 falla sin decir que no admite la tarjeta y la 13.0.85 tampoco funciona. Mirar $K/despues/cupti.txt." ;;
esac
[ $despues = pasa ] || monta vuelta 12
