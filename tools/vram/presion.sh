#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# tools/vram/presion.sh [SALIDA]: compila mtl_presion y lo corre: ¿la memoria privada de una app quieta sobrevive a la
# tarjeta llena (pasa a RAM y vuelve sin errores)? Dura menos de 2 min y la pantalla puede ir lenta mientras tanto.
# Toma el cerrojo ~/xnu-nvg-work/.gpu-lock. No instala nada ni usa CUDA. NVML: el libnvidia-ml.dylib de
# native/cuda/build_cuda_dylib.sh (NVG_NVML_DIR lo fija); cabeceras de Vulkan: VULKAN_INCLUDE.
set -u
H=$(cd "$(dirname "$0")" && pwd); X=$(cd "$H/../.." && pwd)
O=${1:-$HOME/xnu-nvg-work/medicion/vram/$(date +%Y%m%d-%H%M%S)}; mkdir -p "$O" || exit 1
N=${NVG_NVML_DIR:-$HOME/xnu-nvg-work/cuda/build}
[ -r "$N/libnvidia-ml.dylib" ] || { echo "falta libnvidia-ml.dylib (NVG_NVML_DIR)"; exit 2; }
V=${VULKAN_INCLUDE:-$HOME/xnu-nvg-work/vkapp/prefix/include}
xcrun clang -arch x86_64 -O2 -Wall -fobjc-arc -I"$X/metal/core" -I"$V" "$H/mtl_presion.m" -o "$O/mtl_presion" \
    -framework Metal -framework Foundation -framework IOKit || exit 2
pgrep -if 'minecraft|net\.minecraft' >/dev/null && { echo "Minecraft abierto: no se prueba"; exit 3; }
L=$HOME/xnu-nvg-work/.gpu-lock
mkdir "$L" 2>/dev/null || { echo "la GPU está en uso: $(cat "$L/owner" 2>/dev/null)"; exit 3; }
echo "presion.sh $(date +%T)" > "$L/owner"; trap 'rm -rf "$L"' EXIT
t0=$(date '+%Y-%m-%d %H:%M:%S')
NVG_LOG_STDERR=1 "$O/mtl_presion" "$N/libnvidia-ml.dylib" "$(pgrep -x WindowServer)" > "$O/run.txt" 2> "$O/stderr.txt"; rc=$?
grep -E '^(nvg:|NVGMetal)|VRAM full|answered -' "$O/stderr.txt" > "$O/nvg.txt"
log show --start "$t0" --style compact --predicate 'processID == 0 AND (eventMessage CONTAINS "Xid" OR eventMessage CONTAINS "NVRM" OR eventMessage CONTAINS[c] "xnvg" OR eventMessage CONTAINS "NVG")' > "$O/kernel.txt" 2>&1
cat "$O/run.txt"
echo "rc=$rc  detalle en $O"
exit $rc
