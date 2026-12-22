#!/bin/bash
# tools/cuda-llama.sh deps | build | run MODEL.gguf [PROMPT] | ops [OP]: llama.cpp with its CUDA backend on this Mac, on the
# proprietary CUDA stack (libcuda, libcudart and libcublas behind native/cuda's .dylib), as a real program end to end.
# NVIDIA ships no CUDA compiler for macOS, so the backend's .cu files are compiled by clang (-x cuda): LLVM's release
# build (Apple's clang has no NVPTX target), with NVIDIA's own PTX compiler and libnvfatbin behind bin/ptxas and
# bin/fatbinary of the toolkit tree (native/cuda/build_cuda_dylib.sh).
#   deps   downloads, each checked by SHA-256 or pinned commit: LLVM 19.1.7 (1.6 GB), CMake 3.31.8, llama.cpp, and the
#          CUDA 12.9 headers and build libraries (tools/cuda-toolkit.sh DIR sdk). Run by hand in Terminal.
#   build  the toolkit tree, then llama.cpp (llama-cli, llama-bench) with -DGGML_CUDA=ON. No GPU use.
#   run    one short generation with as many layers on the GPU as fit (GPU test: take the GPU lock first).
set -euo pipefail
X=$(cd "$(dirname "$0")/.." && pwd); V=$HOME/xnu-nvg/vendor-local; D=$V/${NVG_DRIVER_VERSION:-620.85.02}; W=$V/cuda-build; S=$V/cuda-sdk
LLVM=$W/LLVM-19.1.7-macOS-X64; CM=$W/cmake-3.31.8-macos-universal/CMake.app/Contents/bin/cmake; L=$W/llama.cpp
LLAMA_COMMIT=b4db4ebf88c515e9d525c4065748741e0912e829
fetch() {  # fetch URL SHA256 MARKER: download, check, unpack into $W
  [ -e "$3" ] && { echo "ya está: ${3##*/}"; return 0; }
  echo "descargando ${1##*/}"; curl -fL --retry 3 -sS -o "$W/dl.tmp" "$1"
  [ "$(shasum -a 256 "$W/dl.tmp" | cut -d' ' -f1)" = "$2" ] || { echo "SHA-256 distinto: ${1##*/}" >&2; exit 1; }
  tar -xf "$W/dl.tmp" -C "$W"; rm -f "$W/dl.tmp"
}
case "${1:-}" in
deps)
  mkdir -p "$W"
  fetch https://github.com/llvm/llvm-project/releases/download/llvmorg-19.1.7/LLVM-19.1.7-macOS-X64.tar.xz \
        49405e75fbe7ad6f8139a33f59ec8c5112b75b3027405c7b92d19f4c6f02c78a "$LLVM/bin/clang++"
  fetch https://github.com/Kitware/CMake/releases/download/v3.31.8/cmake-3.31.8-macos-universal.tar.gz \
        d1449f969c54d5c00886d5b643340d493dfb3c81cb39ee29b35453395c11ebf7 "$CM"
  if [ ! -d "$L/.git" ]; then git init -q "$L"; git -C "$L" remote add origin https://github.com/ggml-org/llama.cpp; fi
  [ "$(git -C "$L" rev-parse HEAD 2>/dev/null || true)" = "$LLAMA_COMMIT" ] || { git -C "$L" fetch -q --depth 1 origin "$LLAMA_COMMIT"; git -C "$L" checkout -q FETCH_HEAD; }
  bash "$X/tools/cuda-toolkit.sh" "$D" sdk
  echo "CUDA_LLAMA DEPS OK en $W"
  ;;
build)
  [ -x "$LLVM/bin/clang++" ] && [ -x "$CM" ] && [ -d "$L/ggml/src/ggml-cuda" ] || { echo "faltan dependencias: ejecuta primero tools/cuda-llama.sh deps" >&2; exit 2; }
  NVG_CUDA_CLANG="$LLVM/bin/clang++" bash "$X/native/cuda/build_cuda_dylib.sh"
  [ -x "$S/bin/ptxas" ] && [ -x "$S/bin/fatbinary" ] || { echo "el árbol $S no se montó (mira la salida de arriba)" >&2; exit 2; }
  # llama.cpp passes nvcc's flags to whatever compiles CUDA. With clang: nvcc's -use_fast_math is fast division,
  # square root and transcendentals and flushed denormals, but infinities and NaN keep their meaning (llama.cpp masks
  # with -inf), so -ffast-math for the device code without -ffinite-math-only; extended lambdas are always on in clang
  f=$L/ggml/src/ggml-cuda/CMakeLists.txt
  python3 - "$f" <<'PY'
import sys
p=sys.argv[1];s=open(p).read()
want='        set(CUDA_FLAGS -Xarch_device -ffast-math -Xarch_device -fno-finite-math-only -Wno-pedantic)\n'
if 'xnu-nvg: clang' in s:
    i=s.index('xnu-nvg: clang'); j=s.index('\n',i)+1; k=s.index('\n',j)+1
    s=s[:j]+want+s[k:]
else:
    a='    target_compile_options(ggml-cuda PRIVATE "$<$<COMPILE_LANGUAGE:CUDA>:${CUDA_FLAGS}>")'
    assert s.count(a)==1,'ggml-cuda CMakeLists changed'
    s=s.replace(a,'    if (CMAKE_CUDA_COMPILER_ID STREQUAL "Clang")  # xnu-nvg: clang as the CUDA compiler\n'+want+'    endif()\n'+a)
open(p,'w').write(s)
PY
  sdk=$(xcrun --sdk macosx --show-sdk-path)
  # __CUDA_ARCH_LIST__ is nvcc's list of the architectures compiled for; llama.cpp picks host code paths by it
  cuflags="--cuda-path=$S --cuda-gpu-arch=sm_90 -Wno-unknown-cuda-version -D_ALLOW_UNSUPPORTED_LIBCPP -D__CUDA_ARCH_LIST__=900 -Xclang -target-sdk-version=12.5 -include $S/nvg-compat/nvg_cuda_clang_fix.h -isysroot $sdk -nostdinc++ -isystem $S/nvg-compat -isystem $LLVM/lib/clang/19/include/cuda_wrappers -isystem $sdk/usr/include/c++/v1"
  "$CM" -S "$L" -B "$W/llama-build" -DCMAKE_BUILD_TYPE=Release -DCMAKE_OSX_ARCHITECTURES=x86_64 -DGGML_CUDA=ON -DGGML_METAL=OFF -DGGML_OPENMP=OFF \
    -DCMAKE_CUDA_COMPILER="$LLVM/bin/clang++" -DCUDAToolkit_ROOT="$S" -DCMAKE_CUDA_FLAGS="$cuflags" -DCMAKE_CUDA_ARCHITECTURES=90 \
    -DCMAKE_CUDA_RUNTIME_LIBRARY=Shared -DCMAKE_SHARED_LIBRARY_SONAME_CUDA_FLAG=-Wl,-install_name,@rpath/ -DCMAKE_SHARED_LINKER_FLAGS=-Wl,-no_fixup_chains -DLLAMA_CURL=OFF -DLLAMA_BUILD_TESTS=ON -DLLAMA_BUILD_SERVER=OFF -DCMAKE_BUILD_RPATH="$X/build"
  "$CM" --build "$W/llama-build" --target llama-completion llama-bench test-backend-ops -j "$(sysctl -n hw.ncpu)"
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
*) echo "uso: tools/cuda-llama.sh deps | build | run MODEL.gguf [PROMPT] | chat [MODEL.gguf] | ops [OP]" >&2; exit 2;;
esac
