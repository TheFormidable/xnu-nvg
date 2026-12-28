#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Matriz de gl_orden con el cerrojo de GPU. Resultado: ~/xnu-nvg-work/gl-orden/resumen.txt
cd "$(dirname "$0")" || exit 1
out="$HOME/xnu-nvg-work/gl-orden"; lock="$HOME/xnu-nvg-work/.gpu-lock"
mkdir -p "$out"
clang -fobjc-arc -Wno-deprecated-declarations -framework Cocoa -framework OpenGL -framework QuartzCore \
    -framework CoreGraphics gl_orden.m -o "$out/gl_orden" || exit 1
mkdir "$lock" 2>/dev/null || { echo "GPU ocupada: $(cat "$lock/owner" 2>/dev/null)"; exit 2; }
echo "OpenGL cuadros atrasados: gl_orden" > "$lock/owner"
trap 'rm -rf "$lock"' EXIT INT TERM
: > "$out/resumen.txt"
for via in "" apple zc0 capa; do
    for caso in "vsync=0 carga=0" "vsync=0 carga=3000" "vsync=1 carga=3000" "w=1920 h=1080 vsync=1 carga=0" "w=1920 h=1080 vsync=0 carga=3000"; do
        echo "== ${via:-nvidia} $caso" | tee -a "$out/resumen.txt"
        "$out/gl_orden" seg=6 $caso $via 2>&1 | tee -a "$out/resumen.txt"
    done
done
/usr/bin/log show --last 8m --style compact --predicate 'subsystem == "com.theformidable.xnu-nvg.gl" AND process == "gl_orden"' \
    > "$out/nvggl.log" 2>&1
