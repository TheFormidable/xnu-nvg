#!/bin/bash
# tools/medicion/vram_ia.sh MODELO.gguf: ¿cuánta VRAM toma llama.cpp (CUDA propietario) y vuelve toda al salir?
# Lee la VRAM con nvg-gpu (NVML de NVIDIA) antes, durante (cada segundo) y 5 s después de una generación de
# tools/cuda-llama.sh run. Es prueba de GPU: toma el cerrojo ~/xnu-nvg-work/.gpu-lock y lo suelta al acabar.
set -u
H=$(cd "$(dirname "$0")" && pwd); X=$(cd "$H/../.." && pwd); B=$HOME/xnu-nvg-work/medicion/bin; M=${1:?modelo .gguf}
[ -x "$B/nvg-gpu" ] || { echo "falta nvg-gpu: tools/medicion/compilar.sh"; exit 2; }
pgrep -f 'llama-(completion|server|bench|cli)' >/dev/null && { echo "ya hay un llama.cpp en marcha; no lo toco"; exit 2; }
mkdir ~/xnu-nvg-work/.gpu-lock 2>/dev/null || { echo "la GPU está en uso: $(cat ~/xnu-nvg-work/.gpu-lock/owner 2>/dev/null)"; exit 3; }
echo "vram_ia.sh $(date +%T)" > ~/xnu-nvg-work/.gpu-lock/owner; trap 'rm -rf ~/xnu-nvg-work/.gpu-lock' EXIT
O=$HOME/xnu-nvg-work/medicion/ia/$(date +%Y%m%d-%H%M%S); mkdir -p "$O"
used() { "$B/nvg-gpu" -j | sed -n 's/.*"vram_used":\([0-9]*\).*/\1/p'; }
u0=$(used); "$B/nvg-gpu" -l 1 > "$O/nvml.txt" 2>&1 & G=$!
NVG_LLAMA_OUT=$O/llama "$X/tools/cuda-llama.sh" run "$M" > "$O/run.txt" 2>&1; rc=$?
sleep 5; kill $G 2>/dev/null; u1=$(used)
peak=$(awk '!/^#/ && $12 ~ /^[0-9]+$/ { if ($12 > m) m = $12 } END { print m + 0 }' "$O/nvml.txt")
echo "VRAM usada: antes $((u0 >> 20)) MiB, pico ${peak} MiB, 5 s después $((u1 >> 20)) MiB; llama.cpp rc=$rc ($(grep -E 'CUDA_LLAMA RUN' "$O/run.txt" | tail -1))"
d=$(( (u1 - u0) >> 20 )); [ $d -le 64 ] && echo "VRAM_IA PASS: vuelve toda (diferencia ${d} MiB)" || echo "VRAM_IA FAIL: quedan ${d} MiB tras salir"
echo "detalle en $O"
