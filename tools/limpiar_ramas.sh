#!/bin/sh
# 12-dic: borra las ramas contenidas en claude/nvga-24H241 o cuyo PR ya se fusionó (squash). Solo git, sin gh.
# Cada borrado lleva "lease": si la rama avanzó desde que se revisó, git NO la borra.
# Uso: sh tools/limpiar_ramas.sh        (lista y pregunta)   |   sh tools/limpiar_ramas.sh -y
[ -f "$0" ] && { cd "$(dirname "$0")/.." || exit 1; }   # también vale: git show FETCH_HEAD:tools/limpiar_ramas.sh | sh -s -- -y
[ "${1:-}" = "-y" ] || { printf 'Borrar %s ramas de origin? [s/N] ' 28; read -r r; [ "$r" = s ] || exit 0; }
ok=0; skip=0; gone=0
del() {
    cur=$(git ls-remote origin "refs/heads/$1" 2>/dev/null | cut -f1)
    if [ -z "$cur" ]; then gone=$((gone+1)); echo "ya no existe  $1"; return 0; fi
    if git push origin --force-with-lease="refs/heads/$1:$2" ":refs/heads/$1" >/dev/null 2>&1; then ok=$((ok+1)); echo "borrada  $1"; else skip=$((skip+1)); echo "SALTADA  $1 (avanzó: ahora $cur)"; fi
    return 0
}
del claude/build-lib-fresca 9375acf87bd1a17a4ee3627db4c91b024e5a16ce
del claude/cache-layout 65abaa0f5c3b926a652bb45fa35f99dc47905250
del claude/cb-fuga 9448f40272e368c279015962f42df5d044a58c5f
del claude/defaults-validados c5064a55a16df84d748ff71f6ab3c722de6e8dca
del claude/docs-actualizar 30f0fd2ff0170156bdf5e7b2dcdcc7b8502546a7
del claude/done-spin b38d9a5fb02d30b1a5af3a07ae8bab7c1172b092
del claude/foreign-archive 2b59489b20882dc28d1706392a444ac7a3ebca79
del claude/gl-gld-3c 68c58d1a05a4481e789524c0d46c1c35d43d4f02
del claude/k1-cuda-ctx e942d6e7b05019c905f02540a3588a315dc035ae
del claude/k1-ngx-reuse 6eb7600eab0a15663a7b906e8a4df8dcbd6ba41c
del claude/oraculo-compute-ancho 84ad373e5968d9f7cf20e0e890ab6b10c8d3f686
del claude/paridad-100 ea65188aa5b997c8f40222e72552379e9ab1fcf6
del claude/patwc-defecto 16f4ceb9f15a6d97ad68becf7a290dd847f273ee
del claude/pb49-atomicos fb3d58a8ee50a817e0ee2b58793a47ccbbd8ce23
del claude/pendientes-limpieza 0990446c80c8499816d38f8d9ea874883d8385a6
del claude/recuperar-ramas e3e8efd4d4fa8a0f4afec4e5707d132b91c39417
del claude/replace-region d3709d97be45eeded62cff23d55753b6e2458fc7
del claude/spin-defecto 12e3df772ab2dbc5cd74e688a0d9befffe5a95b4
del claude/submit-spin 04a632374ed0086a9ea3506a9723441f24ce7d6f
del claude/teselacion-docs 5f2ff7d692d7b8536251a30c45fbf184eca1cf1c
del claude/teselacion-layout 549e3fcfae3e580183cd2faf89ae8762487ef389
del claude/teselacion-pb52 9ac05c8ca69ce6f2d308af071597e648383a8a2c
del claude/teselacion-reglas e61cc46a31744c7bbe587e3682bdcd28667cb7f8
del claude/teselacion-render caa33d251923ad46e7f460683ab74a778311e3af
del claude/teselacion-s3 69aa68a7c39fc76efd155d1f07d731ece1249184
del claude/teselacion-shader d829bb8a59cb266debdfed2119b9f66f8e50b747
del claude/tess-defecto 45832bb5eba5f339f16f589703981532b3977e5d
del claude/twin-mrt 738d05ca6d6b331eb62a3349d17022e7181fdd17
echo "hecho: $ok borradas, $skip saltadas, $gone ya inexistentes"
