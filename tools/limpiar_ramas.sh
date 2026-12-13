#!/bin/sh
# 13-dic 18h (4.ª limpieza): borra las ramas contenidas en claude/nvga-24H241 o cuyo PR ya se fusionó (squash). Solo git, sin gh.
# Cada borrado lleva "lease": si la rama avanzó desde que se revisó, git NO la borra.
# Uso: sh tools/limpiar_ramas.sh        (lista y pregunta)   |   sh tools/limpiar_ramas.sh -y
[ -f "$0" ] && { cd "$(dirname "$0")/.." || exit 1; }   # también vale: git show FETCH_HEAD:tools/limpiar_ramas.sh | sh -s -- -y
[ "${1:-}" = "-y" ] || { printf 'Borrar %s ramas de origin? [s/N] ' 45; read -r r; [ "$r" = s ] || exit 0; }
ok=0; skip=0; gone=0
del() {
    cur=$(git ls-remote origin "refs/heads/$1" 2>/dev/null | cut -f1)
    if [ -z "$cur" ]; then gone=$((gone+1)); echo "ya no existe  $1"; return 0; fi
    if git push origin --force-with-lease="refs/heads/$1:$2" ":refs/heads/$1" >/dev/null 2>&1; then ok=$((ok+1)); echo "borrada  $1"; else skip=$((skip+1)); echo "SALTADA  $1 (avanzó: ahora $cur)"; fi
    return 0
}
del claude/air2nvvm-100 9ac8cc07842784eae59f110d2f0a120b57fbe18d
del claude/air2nvvm-gpu e713936cc9b97ce8423e6711c63bd8c15d6e7b40
del claude/air2nvvm-rt2 87b2495197332462fffc9843d53a37a0fb0e2088
del claude/d5-buffer-pool 117025a4387d4697fd622c9bc7a0065009e43d08
del claude/d5-dedicated-keep fc8363e1402c62b0f7e884b5c872790588433272
del claude/fbr-aperture-ext 91a0cbb22d03b4775da4a44dbb554cfe721d71af
del claude/fbr-dsr-recover aa213ea971e8c374d5172498c8b221b14f3eda70
del claude/fbr-hdr-quiet c5000e4a9d4c44700377baf903b9cbb68444f9c0
del claude/fbr-rot-honest 12a138b9447f17c22680ce2f0c3e3983627849e8
del claude/fbr-rot-ws 458bf027fd5b003b5422d3d7b052994226bd967e
del claude/fbr-wake-paging 7cac60b26a6fef9a8a5f760d15be63cc1f528c97
del claude/feedback-layout 83f0845a4632460890980226cacca0768e7cde25
del claude/gl-e3-dispatch ec0c95b4443fb129ed6fcde2c538e4c9498e43ca
del claude/gl-e4-window 2d9bff310eea20f84c44012ba1e40801c42a45df
del claude/gl-e4b-gld e47483fa2a0d7a630992783f0e17007295093630
del claude/gl-e4b-k1 9007f473469b02547d36b8daeca3fbde8f791f49
del claude/gl-egl-nvidia fb94d05ed082c6d0e5bd3562c8546231b3392e3b
del claude/gl1b-probe dc90cd7c1bfcb54c290acc86ad50e89a48d5e5b6
del claude/k1-13dic 069ea3c0d0d1bccd1c97cf5a05fdb7268d89cca6
del claude/k1-auto 80bd45306dab907060515774224cd306cc4c573b
del claude/k1-paridad b4eabc79b9e8e49880c2bc5c9e02cd5d24bd5173
del claude/k1-sueno-rot ea592d482090e5c1cd375dde44c92dec0c81a477
del claude/k1usb-pm 444b11b729b8274b28cb9b2ae5b1ee69bb88ffff
del claude/no-fragment d10000ee1737345dbfb127f9909227595c05270c
del claude/nvga-bigpage c2286df6a5d9297743afcf28a7dc869f23e61884
del claude/nvga-sibling-pageoff e8996c189bf57737de0408fff51557ab875f157d
del claude/nvga-videodecode d2e086f3578520ede17d52af925add44cc2910a5
del claude/nvgvideo-vt-av1 87bfdeb24cdf1724479aa16199bfaf711e22c461
del claude/nvgvideo-vtplugin f81046ebb3d2280c3598eaa42c4b19507749dd38
del claude/p3-direct 09e49392d4f6a039edf497c34df3f23151fbe7d2
del claude/paridad-100 21b503cfe4fb60831f6e19b51819b38ea5b5d48d
del claude/paridad-100b f6f190e46230fc666c4e555bbe14bc3b424dcb62
del claude/poll-scratch 4909dd9a4a41a972a8321cae6c94976dd5406049
del claude/present-probe-window 83e0f755e6be6af1af199694ee8e29396253f180
del claude/project-thread-4tylgc 619b0cca828bbabe5ae23d415f1aad301a1d1d71
del claude/project-thread-9sbiho a70ff33c2c6913424f70633b712a41c766b261bb
del claude/quitar-referencias-externas 4c8f8aa38595f46c1872b6cfd0acb5fdca9621d6
del claude/render-segpool 769a462e5d2e35e460512a29f44e5dbbdf6e4e70
del claude/restaurar-fork-libc 52c7565072302df724d430795ef3d241f93720c0
del claude/s3-dump-fresh-refused ceee0e89b2895c29068ed4ee823d789fab12bc14
del claude/skip-pipelines 94eb7616ca1b3dab52b68a344d012e590c834042
del claude/vthw-ivf 479da7dafe3735fcf2d33645b88a525b6973f1b7
del claude/ws-gpu-paridad 565e3df49fe9d109bc8dcd9963da9d8e3a928e1a
del claude/ws-gpu-zero 3b59040bff482e0c3117c80912d3642728f8f3d7
del claude/xid-linear-zeta 95f264eec4fcd66613d1f24fb1015b5b9ad6e8d4
echo "hecho: $ok borradas, $skip saltadas, $gone ya inexistentes"
