#!/bin/bash
# Doble clic: chat con Qwen, casi todas las capas en la GPU (32/33), contexto pequeño (2048). Toma el cerrojo de la GPU.
M="${1:-$HOME/Downloads/Qwen3.5-9B-Uncensored-HauhauCS-Aggressive-Q4_K_M.gguf}"
C="$HOME/xnu-nvg/vendor-local/cuda-build/llama-build/bin/llama-completion"
CTX=2048
[ -x "$C" ] || { echo "falta compilar: ~/xnu-nvg-work/cuda/tools/cuda-llama.sh build"; read -r; exit 2; }
L=$HOME/xnu-nvg-work/.gpu-lock
until mkdir "$L" 2>/dev/null; do echo "GPU ocupada por: $(cat "$L/owner" 2>/dev/null); espero..."; sleep 15; done
echo "Isaac: chat Qwen $(date)" > "$L/owner"; trap 'rm -rf "$L"' EXIT INT TERM
echo "Primera respuesta: ~3-4 min compilando kernels (luego va a caché). Salir: Ctrl+C dos veces o /exit."
"$C" -m "$M" -ngl auto -fitt 256 -ub 256 -c $CTX -cnv   # auto+margen 256 MiB+ubatch 256: 32/33 capas en la RTX 5050 (-ngl 99 se queda sin VRAM). Sin --jinja: con jinja se cae (out_of_range) en el 2.º mensaje
