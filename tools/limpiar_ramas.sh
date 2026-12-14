#!/bin/sh
# 14-dic 03h (5.ª limpieza; norma de Isaac: todo en claude/nvga-24H241, ramas solo si hace falta): borra las ramas contenidas en claude/nvga-24H241. Solo git, sin gh.
# Cada borrado lleva "lease": si la rama avanzó desde que se revisó, git NO la borra.
# Uso: sh tools/limpiar_ramas.sh        (lista y pregunta)   |   sh tools/limpiar_ramas.sh -y
[ -f "$0" ] && { cd "$(dirname "$0")/.." || exit 1; }   # también vale: git show FETCH_HEAD:tools/limpiar_ramas.sh | sh -s -- -y
[ "${1:-}" = "-y" ] || { printf 'Borrar %s ramas de origin? [s/N] ' 13; read -r r; [ "$r" = s ] || exit 0; }
ok=0; skip=0; gone=0
del() {
    cur=$(git ls-remote origin "refs/heads/$1" 2>/dev/null | cut -f1)
    if [ -z "$cur" ]; then gone=$((gone+1)); echo "ya no existe  $1"; return 0; fi
    if git push origin --force-with-lease="refs/heads/$1:$2" ":refs/heads/$1" >/dev/null 2>&1; then ok=$((ok+1)); echo "borrada  $1"; else skip=$((skip+1)); echo "SALTADA  $1 (avanzó: ahora $cur)"; fi
    return 0
}
del claude/auditoria-diario f321b9ea2228d41fe5f76386e621e763918a243a
del claude/docs-k1-diario 9962c15ab8cf1eb4fada4e0af75898f1ec69d1f9
del claude/gl-general 53dd26016e00ccdb0d3fc7f808bf0ee38d7c58a1
del claude/juegos-ab-chess fa93af30e761754fda72ba8e4cde07e57dad9585
del claude/k1-13dic-rt-hdr c066ac8804119bf6f86f12823a748e1670c132ca
del claude/k1-diario-arreglos 415cd2b10135f9fa81205ce52011aa25c8408ad1
del claude/nvga-scanout-tabla 4afdc5765c2e6ac7a25e735dfe004a85b0445352
del claude/rendimiento-linux 9bbf7112f385f603a973f69a8119841843c55734
del claude/nvgmetal-cb-fail-log fd1f6edce83e6ef2950b8ba8549098ce72bf705d
del claude/vt-session-fallback dc62f99f9dae610e5917437a3c2a42a6e49ed569
del claude/nvgrm-kmap-keep f18a3032593a652654f681f8b9131fa51794f376
del claude/s3-dump-all 36a259344e3ff831501783be20a4282937547a8c
del claude/project-thread-8dpa5s c0d67d95de5e8b1ed350808b0064deae6ab1937b
echo "hecho: $ok borradas, $skip saltadas, $gone ya inexistentes"
