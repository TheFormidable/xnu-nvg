#!/bin/bash
# tools/cuda-llama.sh build | run MODEL.gguf [PROMPT] | chat [MODEL.gguf] | ops [OP]: llama.cpp with its CUDA backend on this
# Mac, on the proprietary CUDA stack (libcuda, libcudart and libcublas behind native/cuda's .dylib), as a real program end
# to end. Its source is not touched.
#   build  the CUDA toolkit (tools/xnvg-cuda setup), and llama.cpp at a pinned commit with -DGGML_CUDA=ON. No GPU use.
#   run    one short generation with as many layers on the GPU as fit (GPU test: take the GPU lock first).
set -euo pipefail
X=$(cd "$(dirname "$0")/.." && pwd); V=${NVG_VENDOR_ROOT:-$X/vendor-local}; W=$V/cuda-build; L=$W/llama.cpp
LLAMA_COMMIT=b4db4ebf88c515e9d525c4065748741e0912e829
case "${1:-}" in
build)
  "$X/tools/xnvg-cuda" setup
  if [ ! -d "$L/.git" ]; then git init -q "$L"; git -C "$L" remote add origin https://github.com/ggml-org/llama.cpp; fi
  [ "$(git -C "$L" rev-parse HEAD 2>/dev/null || true)" = "$LLAMA_COMMIT" ] || git -C "$L" fetch -q --depth 1 origin "$LLAMA_COMMIT"
  git -C "$L" checkout -q -f "$LLAMA_COMMIT"   # -f: this script used to change its CMakeLists.txt
  # without Metal: the card is one, and llama.cpp would share the model out between it and itself
  "$X/tools/xnvg-cuda" cmake -S "$L" -B "$W/llama-build" -DCMAKE_BUILD_TYPE=Release -DGGML_CUDA=ON -DGGML_METAL=OFF -DLLAMA_BUILD_TESTS=ON -DLLAMA_BUILD_SERVER=OFF
  "$X/tools/xnvg-cuda" cmake --build "$W/llama-build" --target llama-completion llama-bench test-backend-ops -j "$(sysctl -n hw.ncpu)"
  ls -l "$W/llama-build/bin/llama-completion" && echo "CUDA_LLAMA BUILD PASS $W/llama-build/bin/llama-completion"
  ;;
run)
  m=${2:?modelo .gguf}; p=${3:-Explain in two sentences what a GPU does.}; O=${NVG_LLAMA_OUT:-$W/run}; mkdir -p "$O"
  [ -x "$W/llama-build/bin/llama-completion" ] || { echo "falta compilar: tools/cuda-llama.sh build" >&2; exit 2; }
  # NVG_LLAMA_NGL: layers on the GPU; unset = llama.cpp fits as many as the free video memory holds
  ngl=""; [ -z "${NVG_LLAMA_NGL:-}" ] || ngl="-ngl $NVG_LLAMA_NGL"
  perl -e 'alarm shift; exec @ARGV' 900 "$W/llama-build/bin/llama-completion" -m "$m" $ngl -v -c 2048 -n 96 --seed 1 --temp 0 -no-cnv --no-warmup -p "$p" > "$O/stdout.txt" 2> "$O/stderr.txt" < /dev/null && rc=0 || rc=$?
  grep -E "offloaded [0-9]+/[0-9]+ layers|CUDA0|ggml_cuda_init|eval time|load time|total time|error|failed|free device memory|projected" "$O/stderr.txt" | cut -c1-220 | tail -30
  echo "--- texto generado"; tail -c 1200 "$O/stdout.txt"; echo
  off=$(grep -Eo "offloaded [0-9]+/[0-9]+ layers" "$O/stderr.txt" | tail -1); tps=$(grep -E "(llama|common)_perf.* eval time" "$O/stderr.txt" | grep -v prompt | grep -Eo "[0-9.]+ tokens per second" | tail -1)
  n=${off#offloaded }; n=${n%% layers}
  if [ $rc = 0 ] && [ -n "$off" ] && [ "${n%/*}" -gt 0 ] && [ -n "$tps" ] && [ -s "$O/stdout.txt" ]; then echo "CUDA_LLAMA RUN PASS $off on the GPU, $tps"
  else echo "CUDA_LLAMA RUN FAIL rc=$rc ${off:-sin línea offloaded} ${tps:-sin velocidad} (salida en $O)"; exit 1; fi
  ;;
ops)
  # llama.cpp's own per-operation check: every backend operation on the GPU against the CPU result, no model needed.
  # $2 = one operation name (default all); GGML_CUDA_PDL=0 in the environment turns programmatic dependent launch off.
  O=${NVG_LLAMA_OUT:-$W/ops}; mkdir -p "$O"; t=$W/llama-build/bin/test-backend-ops
  [ -x "$t" ] || { echo "falta compilar: tools/cuda-llama.sh build" >&2; exit 2; }
  perl -e 'alarm shift; exec @ARGV' "${NVG_LLAMA_LIMIT:-1800}" "$t" test -b CUDA0 ${2:+-o "$2"} > "$O/ops-stdout.txt" 2> "$O/ops-stderr.txt" < /dev/null && rc=0 || rc=$?
  grep -E "FAIL|not supported|error|tests passed|Backend .*: " "$O/ops-stdout.txt" "$O/ops-stderr.txt" | cut -c1-220 | tail -40
  ok=$(grep -c "OK" "$O/ops-stdout.txt" || true); bad=$(grep -c "FAIL" "$O/ops-stdout.txt" || true)
  if [ $rc = 0 ] && [ "$bad" = 0 ] && [ "$ok" -gt 0 ]; then echo "CUDA_LLAMA OPS PASS $ok checks"; else echo "CUDA_LLAMA OPS FAIL rc=$rc ok=$ok fail=$bad (salida en $O)"; exit 1; fi
  ;;
chat)
  # Interactive chat for a person at the Terminal, on the GPU. Takes the shared GPU lock (waits while another test
  # holds it) and gives it back on exit. $2 = model (default: the Qwen in ~/Downloads); NVG_LLAMA_NGL = layers.
  m=${2:-$HOME/Downloads/Qwen3.5-9B-Uncensored-HauhauCS-Aggressive-Q4_K_M.gguf}; c=$W/llama-build/bin/llama-completion   # this llama.cpp builds llama-cli only with the server; llama-completion -cnv is the plain chat
  [ -f "$m" ] || { echo "no encuentro el modelo: $m" >&2; exit 2; }
  if [ ! -x "$c" ]; then echo "compilando llama.cpp (solo la primera vez, sin GPU)..."; "$0" build > "$W/build-chat.log" 2>&1 || { tail -20 "$W/build-chat.log"; exit 2; }; fi
  L=$HOME/xnu-nvg-work/.gpu-lock
  until mkdir "$L" 2>/dev/null; do echo "GPU ocupada por: $(cat "$L/owner" 2>/dev/null); espero..."; sleep 15; done
  echo "Isaac: chat Qwen $(date)" > "$L/owner"; trap 'rm -rf "$L"' EXIT INT TERM
  ngl="-ngl ${NVG_LLAMA_NGL:-99}"   # 33/33 fits on the 5050 with 620.85.02 (k1-results/qwen-33, 53 t/s)
  echo "Primera respuesta: ~3-4 min compilando kernels (luego va a caché). Salir: Ctrl+C dos veces o /exit."
  "$c" -m "$m" $ngl -c 8192 -cnv   # sin --jinja: con la plantilla jinja de Qwen cae (out_of_range) en el 2.º mensaje
  ;;
*) echo "uso: tools/cuda-llama.sh build | run MODEL.gguf [PROMPT] | chat [MODEL.gguf] | ops [OP]" >&2; exit 2;;
esac
