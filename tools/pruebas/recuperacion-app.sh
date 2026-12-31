#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# tools/pruebas/recuperacion-app.sh [arreglo] [sinfallo] [ARGUMENTOS...]: B5, recuperación de la GPU en una app (no en WindowServer).
# Lanza nvgmetal_recover con --fault-at 120 --frames 2400 (y los ARGUMENTOS extra, p. ej. --window) bajo el cerrojo de GPU:
# provoca UN fallo de GPU real (una escritura a 0xdead00000000) en el canal de la sonda, no en el del escritorio.
# Con «sinfallo» como primer argumento no provoca nada: la sonda da su dispositivo por perdido (--lose-at 120 --frames 900)
# y la reconstrucción que sigue es la real, sobre una GPU sana. No debe salir ningún Xid.
# Con «arreglo» delante usa el bundle sin instalar ~/xnu-nvg-work/b5/app-fix/install/NVGMetal.bundle en vez del instalado
# (un arreglo de NVGMetal que aún no va en el paquete arrancado).
#   NVG_RECOVER_PROBE  la sonda (por omisión ~/xnu-nvg-work/b5/app-head/nvgmetal_recover)
#   NVG_RECOVER_BUNDLE el bundle (por omisión el instalado, /Library/GPUBundles/NVGMetal.bundle: la prueba es del paquete
#                      arrancado; uno sin instalar solo con esta variable)
# Guarda stdout/stderr y el registro unificado de la sonda en ~/xnu-nvg-work/k1-results/b5-app-20261225/ y resume:
# línea final, «device rebuilt after a GPU fault», «rebuild failed», las seis marcas de la fachada, pid de WindowServer
# y Xid del kernel antes y después. Sin sudo. bash 3.2.
export NVG_STDERR=1   # las líneas del propio driver, que no salen en un programa si no se piden (native/nvg_stderr.h)
W=$HOME/xnu-nvg-work
P=${NVG_RECOVER_PROBE:-$W/b5/app-head/nvgmetal_recover}
B=${NVG_RECOVER_BUNDLE:-/Library/GPUBundles/NVGMetal.bundle}
[ "$1" = arreglo ] && { B=$W/b5/app-fix/install/NVGMetal.bundle; shift; }
OUT=$W/k1-results/b5-app-20261225
MODO="--fault-at 120 --frames 2400"
[ "$1" = sinfallo ] && { MODO="--lose-at 120 --frames 900"; shift; }
L=$W/.gpu-lock
[ -x "$P" ] || { echo "recuperacion-app: no está la sonda $P"; exit 2; }
[ -d "$B" ] || { echo "recuperacion-app: no está el bundle $B"; exit 2; }
mkdir -p "$OUT" || exit 2

xid() { /usr/bin/log show --last boot --predicate 'process == "kernel" AND eventMessage CONTAINS "Xid"' 2>/dev/null | grep -c 'NVRM.*Xid'; }

i=0
until mkdir "$L" 2>/dev/null; do
    [ $i -ge 40 ] && { echo "recuperacion-app: cerrojo de GPU cogido 20 min: $(cat "$L/owner" 2>/dev/null)"; exit 3; }
    [ $i -eq 0 ] && echo "recuperacion-app: espero el cerrojo ($(cat "$L/owner" 2>/dev/null))"
    i=$((i + 1)); sleep 30
done
echo "Recuperar la GPU tras un fallo real: recuperacion-app.sh (nvgmetal_recover $MODO)" > "$L/owner"
trap 'rm -rf "$L"' EXIT

t=$(date +%Y%m%d-%H%M%S)
ws0=$(pgrep -x WindowServer)
x0=$(xid)
desde=$(date '+%Y-%m-%d %H:%M:%S')
echo "recuperacion-app: WindowServer $ws0, Xid $x0; sonda $P sobre $B"
case "$MODO" in
--fault*) echo "Fallo de GPU provocado en un programa de prueba (no en el escritorio). Tarda hasta 2 minutos; guarda tu trabajo antes." ;;
*) echo "Reconstrucción sin fallo de GPU en un programa de prueba (no en el escritorio). Tarda menos de 1 minuto." ;;
esac
perl -e 'alarm 900; exec @ARGV' "$P" "$B" $MODO "$@" > "$OUT/$t.out" 2> "$OUT/$t.err"
rc=$?
sleep 2
ws1=$(pgrep -x WindowServer)
x1=$(xid)
/usr/bin/log show --start "$desde" --predicate 'process == "nvgmetal_recover"' --style compact > "$OUT/$t.log" 2>/dev/null
rm -rf "$L"; trap - EXIT

{
    echo "sonda rc=$rc: $(tail -1 "$OUT/$t.out")"
    grep -E '^(fault:|lose:|FAIL|frame [0-9]+: first good|good frames|seconds|failed frames)' "$OUT/$t.out"
    echo "device rebuilt after a GPU fault: $(cat "$OUT/$t.err" "$OUT/$t.log" | grep -c 'device rebuilt after a GPU fault')"
    echo "rebuild failed: $(cat "$OUT/$t.err" "$OUT/$t.log" | grep -c 'rebuild failed')"
    cat "$OUT/$t.err" "$OUT/$t.log" | grep -E -o 'nvg: rebuild: .*|nvg: [0-9]+ new memories had.*|device lost, not rebuilt: .*' | sort | uniq -c
    for k in NVG_HEAP_FREE_PINNED NVG_FREE_REFUSED NVG_DMA_UNMAP_REFUSED NVG_HEAP_FREE_UNBOUND NVG_DMA_UNMAP_UNTRACKED NVG_OSDESC_REFUSED; do
        echo "$k: $(cat "$OUT/$t.err" "$OUT/$t.log" | grep -c "$k")"
    done
    if [ "$ws0" = "$ws1" ]; then echo "WindowServer: $ws0 (el mismo)"; else echo "WindowServer: $ws0 -> $ws1 (CAMBIÓ)"; fi
    echo "Xid del kernel: $x0 antes, $x1 después"
} | tee "$OUT/$t.resumen.txt"
echo "recuperacion-app: ficheros en $OUT/$t.*"
exit $rc
