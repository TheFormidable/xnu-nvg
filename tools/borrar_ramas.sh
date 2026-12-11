#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Borra del remoto las ramas de docs/RAMAS-BORRADAS.md. Antes de cada borrado comprueba que SIGUE totalmente contenida en
# claude/nvga-24H241 (ahead_by = 0) y que no es la base ni la cabeza de un PR abierto: lo que no cumple se salta.
#   tools/borrar_ramas.sh          solo lista lo que borraría
#   tools/borrar_ramas.sh --yes    borra (con tu sesión de gh)
# Recuperar una: git branch NOMBRE SHA && git push origin NOMBRE   (el SHA está en la lista)
set -u
R=TheFormidable/xnu-nvg
YES=0; [ "${1:-}" = --yes ] && YES=1
here=$(cd "$(dirname "$0")" && pwd)
LIST=$here/../docs/RAMAS-BORRADAS.md
prot=$(gh api "repos/$R/pulls?state=open&per_page=100" --jq '.[]|.head.ref,.base.ref' | sort -u)
n=0; skipped=0
grep -E '^\| [a-z]' "$LIST" | grep -v '^| rama ' | awk -F'|' '{gsub(/ /,"",$2);gsub(/ /,"",$3);print $2,$3}' | while read -r b sha; do
  [ "$b" = main ] || [ "$b" = claude/nvga-24H241 ] && continue
  if printf '%s\n' "$prot" | grep -qx "$b"; then echo "SALTO (PR abierto) $b"; continue; fi
  enc=$(printf %s "$b" | sed 's|/|%2F|g')
  ahead=$(gh api "repos/$R/compare/claude%2Fnvga-24H241...$enc" --jq .ahead_by 2>/dev/null || echo ?)
  if [ "$ahead" != 0 ]; then echo "SALTO (ahead=$ahead) $b"; continue; fi
  if [ "$YES" = 1 ]; then gh api -X DELETE "repos/$R/git/refs/heads/$b" >/dev/null 2>&1 && echo "borrada $b" || echo "FALLO $b"
  else echo "borraría $b ($sha)"; fi
done
