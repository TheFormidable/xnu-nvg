#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# Host test of tools/cuda-sistema.sh and of the tree's lib/ (native/cuda/tools/tree_lib.sh): in a stand-in /usr/local, that
# CUDA is found under every name programs and builds use, that nothing of the person's is touched, and that it all comes off.
set -uo pipefail
H=$(cd "$(dirname "$0")" && pwd -P); T=$(cd "$(mktemp -d)" && pwd -P); trap 'chmod -R u+w "$T"; rm -rf "$T"' EXIT; fails=0; n=0
t() { n=$((n + 1)); if "${@:2}"; then :; else fails=$((fails + 1)); echo "FAIL $1"; sed 's/^/     | /' "$T/out" | head -5; fi; }
O=$T/home/xnu-nvg-motores/xnu-nvg/build; S=$T/home/xnu-nvg-motores/xnu-nvg/vendor-local/cuda-sdk; P=$T/usr/local
mkdir -p "$O" "$S/bin" "$S/lib" "$S/include" "$P/lib" "$P/bin"
printf '%s\n' 'cuda 1' 'cudart 12' 'cublas 12' 'cufft 11' 'cupti 13' 'nvidia-ml 1' 'nvptxcompiler 1' 'nvcuvid 1' 'OpenCL 1' 'cudnn 9' > "$O/nvg-cuda-libs"
for l in cuda cudart cublas cufft cupti nvidia-ml nvptxcompiler nvcuvid OpenCL; do echo "$l" > "$O/lib$l.dylib"; done   # cuDNN was not brought
for b in nvcc nvidia-smi ptxas; do printf '#!/bin/sh\necho %s\n' $b > "$S/bin/$b"; chmod +x "$S/bin/$b"; done
ln -s /nowhere/libold.dylib "$S/lib/libold.dylib"; echo archive > "$S/lib/libcudadevrt.a"

# ---- the tree
bash "$H/../native/cuda/tools/tree_lib.sh" "$O" "$S" > "$T/out" 2>&1; rc=$?
is() { [ "$(cat "$1" 2>/dev/null)" = "$2" ]; }
t "the tree: each library by its name, by NVIDIA's name with the version, and by the static one's" eval '[ $rc = 0 ] && (for x in cudart.dylib cudart.12.dylib cudart_static.dylib; do is "$S/lib/lib$x" cudart || exit 1; done)'
t "and by Linux's names, for a program whose rpath is this folder" eval '(for x in cudart.so cudart.so.12; do is "$S/lib/lib$x" cudart || exit 1; done) && is "$S/lib/libcuda.so.1" cuda && is "$S/lib64/libcupti.so.13" cupti'
t "lib64 too" is "$S/lib64/libcublas.12.dylib" cublas
t "cuFFT's other static one" is "$S/lib/libcufft_static_nocallback.dylib" cufft
t "the driver's have no static one" eval '[ ! -e "$S/lib/libcuda_static.dylib" ] && [ ! -e "$S/lib/libnvidia-ml_static.dylib" ] && is "$S/lib/libcuda.1.dylib" cuda'
t "one that was not brought is not there" eval '[ ! -L "$S/lib/libcudnn.dylib" ]'
t "a link of before is gone, and what is not a link stays" eval '[ ! -L "$S/lib/libold.dylib" ] && is "$S/lib/libcudadevrt.a" archive'
t "libcudart.dylib leads straight to the build: that is how a tree says whose it is" [ "$(readlink "$S/lib/libcudart.dylib")" = "$O/libcudart.dylib" ]

# ---- the system. sudo is a stand-in that notes it was asked
mkdir "$T/fake"; printf '#!/bin/sh\necho "$*" >> "%s/sudo"\nchmod -R u+w "%s"\nexec "$@"\n' "$T" "$P" > "$T/fake/sudo"; chmod +x "$T/fake/sudo"
sis() { PATH="$T/fake:$PATH" NVG_CUDA_PREFIX=$P bash "$H/cuda-sistema.sh" "$@" > "$T/out" 2>&1; rc=$?; }
names() { (cd "$P" && find . -type l | sort | tr '\n' ' '); }
sis estado; t "before: it says it is not there" eval '[ $rc = 1 ] && grep -q "xnvg cuda" "$T/out"'
echo mine > "$P/bin/ollama"; echo brew > "$P/lib/libomp.dylib"; ln -s /Applications/Ollama.app/x "$P/bin/ollama2"
for l in cuda nvcuvid; do ln -s "$O/lib$l.dylib" "$P/lib/lib$l.so.1"; done   # what the installer left until now
before=$(names)
sis poner "$S"
t "it is put" eval '[ $rc = 0 ] && [ ! -e "$T/sudo" ]'
t "/usr/local/cuda, as on Linux" eval '[ "$(readlink "$P/cuda")" = "$S" ] && [ -d "$P/cuda/include" ]'
t "nvcc and nvidia-smi in the PATH" eval '[ "$("$P/bin/nvcc")" = nvcc ] && [ "$("$P/bin/nvidia-smi")" = nvidia-smi ]'
t "a library by each name programs ask the system for: macOS's and Linux's, with the version and without" eval '(for x in libcudart.dylib libcudart.12.dylib libcudart.so libcudart.so.12; do is "$P/lib/$x" cudart || exit 1; done)'
t "each with its own version" eval 'is "$P/lib/libcuda.so.1" cuda && is "$P/lib/libcufft.so.11" cufft && is "$P/lib/libcupti.13.dylib" cupti && is "$P/lib/libnvidia-ml.so.1" nvidia-ml'
t "the links of before are now these" eval 'case $(readlink "$P/lib/libcuda.so.1") in "$P/cuda/lib/"*) ;; *) false ;; esac'
t "OpenCL by its Linux name alone: macOS has its own" eval 'is "$P/lib/libOpenCL.so.1" OpenCL && [ ! -L "$P/lib/libOpenCL.dylib" ]'
t "the PTX compiler is the tree's own business, and so are the static names" eval '! names | grep -qE "nvptxcompiler|_static"'
t "nothing of the person's changed" eval 'is "$P/bin/ollama" mine && is "$P/lib/libomp.dylib" brew && [ "$(readlink "$P/bin/ollama2")" = /Applications/Ollama.app/x ]'
placed=$(names); sis poner "$S"; t "putting it again changes nothing" eval '[ $rc = 0 ] && [ "$(names)" = "$placed" ]'
sis estado; t "it says it is there" eval '[ $rc = 0 ] && grep -q "$S" "$T/out"'
# a library that is no longer in the tree, and a tree of another folder
sed -i.x 's/cupti 13/cupti 12/' "$O/nvg-cuda-libs"; bash "$H/../native/cuda/tools/tree_lib.sh" "$O" "$S"; sis poner "$S"
t "when a library changes version the old name goes" eval 'is "$P/lib/libcupti.so.12" cupti && [ ! -L "$P/lib/libcupti.so.13" ]'
S2=$T/other/xnu-nvg/vendor-local/cuda-sdk; mkdir -p "$S2"; cp -R "$S/." "$S2/"; sis poner "$S2"
t "another tree of ours takes its place" [ "$(readlink "$P/cuda")" = "$S2" ]
sis poner "$S"
rm "$P/lib/libcudart.so.12"; sis estado; t "a link that is missing is said" eval '[ $rc = 1 ] && grep -q "libcudart.so.12" "$T/out"'
sis poner "$S"; sis volver
t "the way back leaves what there was, the links the installer put before included" eval '[ $rc = 0 ] && [ "$(names)" = "$before" ] && [ "$(readlink "$P/lib/libcuda.so.1")" = "$O/libcuda.dylib" ] && [ ! -e "$S/nvg-antes" ]'
sis volver; t "and going back twice changes nothing" eval '[ $rc = 0 ] && [ "$(names)" = "$before" ]'
sis poner "$S"; sis quitar
t "taking it off leaves what was the person's, without our old links" eval '[ $rc = 0 ] && [ "$(names)" = "./bin/ollama2 " ] && is "$P/bin/ollama" mine && is "$P/lib/libomp.dylib" brew'
t "and the tree" is "$S/lib/libcudart.dylib" cudart
sis quitar; t "taking it off twice is no error" eval '[ $rc = 0 ] && [ "$(names)" = "./bin/ollama2 " ]'

# ---- what is somebody else's
echo other > "$P/bin/nvcc"; echo other > "$P/lib/libcudart.dylib"; ln -s /opt/x/libcublas.so "$P/lib/libcublas.so"
sis poner "$S"
t "a program or library of the person's by one of those names stays, and it is said" eval '[ $rc = 0 ] && is "$P/bin/nvcc" other && is "$P/lib/libcudart.dylib" other && [ "$(readlink "$P/lib/libcublas.so")" = /opt/x/libcublas.so ] && grep -q "$P/bin/nvcc" "$T/out" && grep -q "$P/lib/libcublas.so" "$T/out"'
t "the rest is put" is "$P/lib/libcudart.so.12" cudart
sis estado; t "and the state names them" eval '[ $rc = 0 ] && grep -q "$P/bin/nvcc" "$T/out"'
sis quitar; t "taking it off leaves them" eval 'is "$P/bin/nvcc" other && is "$P/lib/libcudart.dylib" other && [ -L "$P/lib/libcublas.so" ] && [ ! -L "$P/cuda" ]'
rm -f "$P/bin/nvcc" "$P/lib/libcudart.dylib" "$P/lib/libcublas.so"
mkdir "$P/cuda"; echo NVIDIA > "$P/cuda/version.txt"; before=$(names); sis poner "$S"
t "with a CUDA of the person's in /usr/local/cuda nothing is put, and it is said" eval '[ $rc = 3 ] && [ "$(names)" = "$before" ] && is "$P/cuda/version.txt" NVIDIA && grep -q "$P/cuda" "$T/out"'
sis quitar; t "nor taken off" is "$P/cuda/version.txt" NVIDIA
rm -r "$P/cuda"; ln -s /opt/cuda-12 "$P/cuda"; sis poner "$S"; t "nor when it is a link of the person's" eval '[ $rc = 3 ] && [ "$(readlink "$P/cuda")" = /opt/cuda-12 ]'; rm "$P/cuda"
sis poner "$T/home"; t "a folder that is no tree is refused" eval '[ $rc = 2 ] && [ ! -L "$P/cuda" ]'
sis; t "how to use it" eval '[ $rc = 2 ] && grep -q "poner" "$T/out"'

# ---- the first time in a Mac: /usr/local with nothing, and only root writes there
rm -rf "$P"; mkdir -p "$P"
if [ "$(id -u)" != 0 ]; then
  chmod a-w "$P"; sis poner "$S"; t "without permission it asks for it once, and puts it all" eval '[ $rc = 0 ] && [ "$(wc -l < "$T/sudo" | tr -d " ")" = 1 ] && is "$P/lib/libcudart.so.12" cudart && [ -x "$P/bin/nvcc" ]'
else sis poner "$S"; t "an empty /usr/local" eval '[ $rc = 0 ] && is "$P/lib/libcudart.so.12" cudart && [ -x "$P/bin/nvcc" ]'; fi
[ $fails = 0 ] && { echo "CUDA_SISTEMA PASS $n checks"; exit 0; }
echo "CUDA_SISTEMA FAIL $fails of $n"; exit 1
