#!/bin/sh
# Borra en GitHub las ramas ya integradas en claude/nvga-24H241 (o sin commits propios). Solo git, sin gh.
# Cada borrado lleva "lease": si la rama avanzó desde que se revisó, git NO la borra.
# Uso: sh tools/borrar_ramas_restantes.sh        (lista y pregunta)   |   sh tools/borrar_ramas_restantes.sh -y
# Nota: borrar la cabeza o la base de un PR abierto lo cierra (#20 #30 #100 #113 #158 #163: ya integrados).
[ -f "$0" ] && { cd "$(dirname "$0")/.." || exit 1; }   # también vale: git show FETCH_HEAD:tools/borrar_ramas_restantes.sh | sh -s -- -y
[ "${1:-}" = "-y" ] || { printf 'Borrar %s ramas de origin? [s/N] ' 47; read -r r; [ "$r" = s ] || exit 0; }
ok=0; skip=0; gone=0
del() {
    cur=$(git ls-remote origin "refs/heads/$1" 2>/dev/null | cut -f1)
    if [ -z "$cur" ]; then gone=$((gone+1)); echo "ya no existe  $1"; return 0; fi
    if git push origin --force-with-lease="refs/heads/$1:$2" ":refs/heads/$1" >/dev/null 2>&1; then ok=$((ok+1)); echo "borrada  $1"; else skip=$((skip+1)); echo "SALTADA  $1 (avanzó: ahora $cur)"; fi
    return 0
}
del chatgpt/k1-30 0b62071e1259140918771cb9f17305bf0d0350c6
del chatgpt/k1-36-parity 731d12f27710e55f2545b1f08e4741a81a303643
del claude/air2nvvm f2a490ac73e6074761c5a1accd95091b67ff74a4
del claude/k1-boot1-data 5460983e2dbbdc15d2fb0a8782d3499bc37c9e98
del claude/k1-event-count-lat d80feea726829e248ad9cfc44451466ebf66deb2
del claude/k1-impl c56c47951ce495a623cca6482833725564953b5f
del claude/k1-ngx-sustain 9e38bbeb597e2459bb97b40353fc0776e71f3545
del claude/k1-oracles 84e228cee2738e0fe114eb46bc85184b80cad0e7
del claude/k1-ready 1e78a41db7b964b2c50ac7ac679706205c074314
del claude/k1-texel 4d955afb2140c2756f6a202afada131724b736c3
del claude/mem-driver a278e274bd641668464a84e7a9a3824ef1d890b1
del claude/mem-manager 513bdd416058251c8589789816ca062338f1dad5
del claude/metaltest-fixes 6c6355c6abc895df287645507319a3dd7d1122c0
del claude/mfx-ngx-bridge e2558c89ac0528fba7b921e211d6c884ff3d97bb
del claude/nvg-abi-realloc f962f68b93b6c658469c2c4dd05af6ec8cb17ea3
del claude/nvga-a4-fork-reuse 95513bdaa27e0f0a465cb48b6ad0524053192b2c
del claude/nvgfb-early-open 79f5a3e42cd4130a745a07d2e4258e3d4cce0115
del claude/nvgmetal-args-heapraw d8a8bf8f2fb898b3c667a6ac2428170032032cb2
del claude/nvgmetal-core-sparse 34eac9ae36261b18e126691f57d8bd52f992b707
del claude/nvgmetal-f4-pack 580ee93558f13008c16714cd9032ac1d1d27277f
del claude/nvgmetal-m3 8797af6339e566aa8273fbc6504911ca2fae0340
del claude/nvgmetal-present-p3 f7231603cf62776abea5ab524d84fcf472c2ca9c
del claude/nvgmetal-textures-caps a01a9fb69d160f196fe9f62a6831b27c61bbbe2f
del claude/nvgmetal-textures-fix 5c2fbd813c3613fac1eb4d241e2351d795f6f266
del claude/nvgmetal-ws-present-3 b2623d12c514a0dfa579fb9957ba69329e75e736
del claude/nvgrm-acc-client 701fca934351c80a5fa48838c14d16434bca8760
del claude/nvgrm-devmem-copyprop 45edbfd00984f0a727a101e0de6137ece70ecb23
del claude/nvgrm-k1 57e9debf7115a0c7144ab3ae2f5854eb204a1027
del claude/nvgrm-uvm-u0u1 bd67b26bf630f5ba8e6b5b842bd97291b9b5d24e
del claude/nvgrm-uvm-u4u6-s149 eb1dc11428a78fdf13d15067dd77370a516f469e
del claude/nvgrm-uvm-u4 f90cfa75cd05c37065f42e6e801e6a4e2e5d0cba
del claude/pageable-profile de07f6d2f4c2efa219462eb553ad88d054718277
del claude/paridad-acc-pace dab77d17fa86e85af8926d6161d8d72c9633a758
del claude/paridad-fbr-gamma-cursor fce7623a3be0524ee3bf6110a8ee4e7bfabefd54
del claude/paridad-mtl-vramgate cce688290ebfdc9f7d1b49e21dd606bf1a5a057d
del claude/paridad-pager ce81a843eebfe8f3f3127485579833f9a65bc77c
del claude/paridad-rmp-pat d79d10df77e87c5291f3dbfdf2670da725bf604a
del claude/paridad-t2 7d6888c843340ac8729299ffa177cca4b391d95e
del claude/paridad-t3 9bf2f04a4469f22ffea31a85ad1a864d03e55913
del claude/rt-heap-cached 028d60231ff1790eb05ad591678c47973d0d3f06
del claude/ulp-precision 4c1ddef81e38d68bdc7790342cd9236b866c2f43
del gfx-event-latency 40dc20ca6597a559918ad5832423cc7c0624fea0
del research/nvvm-graphics 8c5bfdd4fc65de50a4085aa998a219dc9dd9dbd7
del stage145-metal-proprietary 0586c3d9b9f4dacbc4184373cc5e1da39ce40a37
del stage149-nvgrm 188bda0ec30fffa253577e869483123aa588e277
del claude/k1-cuda-ctx e942d6e7b05019c905f02540a3588a315dc035ae
del claude/k1-ngx-reuse 6eb7600eab0a15663a7b906e8a4df8dcbd6ba41c
echo "hecho: $ok borradas, $skip saltadas, $gone ya inexistentes"
