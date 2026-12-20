#!/bin/bash
# Doble clic: chat con Qwen, las 33 capas en la GPU vía CUDA Unified Memory (UVM), contexto 2048. Toma el cerrojo de la GPU.
# Por defecto usa UVM (33/33 capas, ~54 t/s). Con --no-uvm: modo clásico (32/33 capas, ~43 t/s).
# Uso: "Chat Qwen (GPU).command" [--no-uvm] [modelo.gguf]
UVM=1
[ "$1" = "--no-uvm" ] && { UVM=0; shift; }
[ "$1" = "--uvm" ] && shift
M="${1:-$HOME/Downloads/Qwen3.5-9B-Uncensored-HauhauCS-Aggressive-Q4_K_M.gguf}"
C="$HOME/xnu-nvg/vendor-local/cuda-build/llama-build/bin/llama-completion"
CTX=2048
[ -x "$C" ] || { echo "falta compilar: ~/xnu-nvg-work/cuda/tools/cuda-llama.sh build"; read -r; exit 2; }
L=$HOME/xnu-nvg-work/.gpu-lock
until mkdir "$L" 2>/dev/null; do echo "GPU ocupada por: $(cat "$L/owner" 2>/dev/null); espero..."; sleep 15; done
echo "Isaac: chat Qwen $(date)" > "$L/owner"; trap 'rm -rf "$L"' EXIT INT TERM
echo "Salir: Ctrl+C dos veces o /exit."
# Sin --jinja: con jinja se cae (out_of_range) en el 2.º mensaje.
if [ $UVM = 1 ]; then
  # UVM: llama.cpp usa cudaMallocManaged y el driver NVIDIA migra las páginas a la VRAM; caben las 33 capas.
  GGML_CUDA_ENABLE_UNIFIED_MEMORY=1 "$C" -m "$M" -ngl 99 -c $CTX -cnv
else
  # Sin UVM, -ngl 99 se queda sin VRAM: auto con margen de 256 MiB y ubatch 256 (32/33 capas).
  "$C" -m "$M" -ngl auto -fitt 256 -ub 256 -c $CTX -cnv
fi
