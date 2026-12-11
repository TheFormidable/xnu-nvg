#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Borra del remoto las ramas de docs/RAMAS-BORRADAS.md SOLO con git (sin gh). Antes de borrar comprueba que cada rama sigue
# totalmente contenida en origin/claude/nvga-24H241: sin commits propios (los merges de PR no cuentan) o con todos sus cambios
# ya idénticos en 24H241. Nunca toca main, 24H241 ni la cabeza/base de los PRs abiertos (lista fija abajo).
#   tools/borrar_ramas.sh          solo lista lo que borraría
#   tools/borrar_ramas.sh --yes    borra (git push origin --delete)
# Recuperar una: git push origin SHA:refs/heads/NOMBRE   (el SHA está en docs/RAMAS-BORRADAS.md)
set -u
YES=0; [ "${1:-}" = --yes ] && YES=1
cd "$(dirname "$0")/.." || exit 1
PROT=" main claude/nvga-24H241 chatgpt/k1-36-parity claude/nvg-abi-realloc claude/nvgmetal-textures-caps claude/nvgrm-acc-client claude/nvgrm-k1 claude/ulp-precision chatgpt/k1-30 claude/nvgmetal-m3 stage145-metal-proprietary claude/air2nvvm "
git fetch -q origin '+refs/heads/*:refs/remotes/origin/*' || { echo "fallo git fetch"; exit 1; }
T=origin/claude/nvga-24H241
LIST=$(git show $T:docs/RAMAS-BORRADAS.md) || exit 1
del=()
while read -r b sha; do
  case "$PROT" in *" $b "*) echo "SALTO (protegida) $b"; continue;; esac
  git rev-parse -q --verify "origin/$b" >/dev/null || { echo "ya no existe $b"; continue; }
  ok=1
  for c in $(git rev-list --no-merges "origin/$b" "^$T"); do
    for p in $(git diff-tree --no-commit-id --name-only -r "$c"); do
      [ "$(git rev-parse -q --verify "$c:$p")" = "$(git rev-parse -q --verify "$T:$p")" ] || { ok=0; break 2; }
    done
  done
  if [ $ok = 1 ]; then del+=("$b"); echo "borraría $b ($sha)"; else echo "SALTO (commits propios) $b"; fi
done < <(printf '%s\n' "$LIST" | grep -E '^\| [a-z]' | grep -v '^| rama ' | awk -F'|' '{gsub(/ /,"",$2);gsub(/ /,"",$3);print $2,$3}')
echo "${#del[@]} ramas contenidas"
if [ "$YES" = 1 ] && [ ${#del[@]} -gt 0 ]; then
  args=(); for b in "${del[@]}"; do args+=(":refs/heads/$b"); done
  git push origin "${args[@]}"
fi
