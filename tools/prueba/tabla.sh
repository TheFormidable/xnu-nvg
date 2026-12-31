#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# tools/prueba/tabla.sh checks.txt...: each claim of afirmaciones.tsv against the CHECK lines of a run (exit 1 = a claim
# fails). tabla.sh --md: the document docs/PRUEBAS.md (what we say and what proves it).
set -u
A=${NVG_AFIRMACIONES:-$(cd "$(dirname "$0")" && pwd)/afirmaciones.tsv}
filas() { grep -v -e '^#' -e '^$' "$A"; }
cuenta() { filas | awk -F'\t' -v m="$1" '$3 == m' | wc -l | tr -d ' '; }
if [ "${1:-}" = --md ]; then
  cat <<'MD'
# Qué decimos y qué lo prueba

Generado con `tools/prueba/tabla.sh --md` desde `tools/prueba/afirmaciones.tsv`; no editar a mano.

| Prueba | Orden | Para quién |
|---|---|---|
| Corta (unos 5 min) | `tools/prueba/corta.sh` (o `sudo xnvg comprobar`) | cualquier usuario |
| Usuario curioso (unos 15 min) | `tools/prueba/curioso.sh --cuda` | antes de publicar; abre apps |
| Dura (2 h) | `tools/prueba/dura.sh` | opcional; puede dejar el equipo sin usar |

| Área | Lo que decimos | Lo prueba | Nota |
|---|---|---|---|
MD
  filas | awk -F'\t' 'BEGIN { m["corta"] = "corta y curioso"; m["curioso"] = "curioso"; m["dura"] = "dura (opcional)"; m["validado"] = "validado por el usuario"; m["manual"] = "a mano"; m["sin-prueba"] = "**sin prueba**"; m["no-verificado"] = "no verificado" }
    { printf "| %s | %s | %s | %s |\n", $1, $2, m[$3], ($5 == "-" ? "" : $5) }'
  printf '\nAutomáticas: %s. Validadas por el usuario: %s. A mano: %s. Sin prueba: %s. No verificado: %s.\n' $(( $(cuenta corta) + $(cuenta curioso) + $(cuenta dura) )) "$(cuenta validado)" "$(cuenta manual)" "$(cuenta sin-prueba)" "$(cuenta no-verificado)"
  exit 0
fi
[ $# -gt 0 ] || { echo "uso: tabla.sh checks.txt... | --md"; exit 2; }
tiene() { grep -h "^CHECK $1 " "${@:3}" 2>/dev/null | sed "s/^CHECK $1 //" | grep -qE -- "$2"; }
bien=0; mal=0; sin=0; T=$(printf '\t')
while IFS=$T read -r area que modo re nota; do
  case $modo in
    manual) r="A MANO" ;;
    validado) r=VALIDADO ;;
    sin-prueba) r="SIN PRUEBA" ;;
    no-verificado) r="NO VERIFICADO" ;;
    *) if tiene FAIL "$re" "$@"; then r=FALLA; mal=$((mal + 1))
       elif tiene PASS "$re" "$@"; then r=BIEN; bien=$((bien + 1))
       else r="SIN RESULTADO"; sin=$((sin + 1)); fi ;;
  esac
  [ "$nota" != - ] && printf '%-14s %s: %s (%s)\n' "$r" "$area" "$que" "$nota" || printf '%-14s %s: %s\n' "$r" "$area" "$que"
done < <(filas)
echo "Afirmaciones con prueba automática: $bien bien, $mal fallan, $sin sin resultado; $(cuenta manual) a mano, $(cuenta sin-prueba) sin prueba, $(cuenta no-verificado) no verificadas."
[ $mal = 0 ]
