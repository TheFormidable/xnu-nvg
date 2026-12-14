#!/bin/sh
# 14-dic 03h (5.ª limpieza; norma de Isaac: todo en claude/nvga-24H241, ramas solo si hace falta): borra las ramas contenidas en claude/nvga-24H241. Solo git, sin gh.
# Cada borrado lleva "lease": si la rama avanzó desde que se revisó, git NO la borra.
# Uso: sh tools/limpiar_ramas.sh        (lista y pregunta)   |   sh tools/limpiar_ramas.sh -y
[ -f "$0" ] && { cd "$(dirname "$0")/.." || exit 1; }   # también vale: git show FETCH_HEAD:tools/limpiar_ramas.sh | sh -s -- -y
[ "${1:-}" = "-y" ] || { printf 'Borrar %s ramas de origin? [s/N] ' 5; read -r r; [ "$r" = s ] || exit 0; }
ok=0; skip=0; gone=0
del() {
    cur=$(git ls-remote origin "refs/heads/$1" 2>/dev/null | cut -f1)
    if [ -z "$cur" ]; then gone=$((gone+1)); echo "ya no existe  $1"; return 0; fi
    if git push origin --force-with-lease="refs/heads/$1:$2" ":refs/heads/$1" >/dev/null 2>&1; then ok=$((ok+1)); echo "borrada  $1"; else skip=$((skip+1)); echo "SALTADA  $1 (avanzó: ahora $cur)"; fi
    return 0
}
del claude/air2nvvm-rt-op 26df711fecd47c4452a85ea2948ae0c01538ce46
del claude/fbr-rot-sizes 49bd5e40710434d6665397d9cff93eb3ea2f4abe
del claude/nvga-24H241-cik 73e937767719d52a700d20757c1ef58e656076ee
del claude/nvga-fullscreen-diag 9b820392d342bf0a0f72c8d51b34f79d5007e904
del claude/nvga-planes-budget f97d4e553969fc9607723cf8b10e8634d8d894ea
echo "hecho: $ok borradas, $skip saltadas, $gone ya inexistentes"
