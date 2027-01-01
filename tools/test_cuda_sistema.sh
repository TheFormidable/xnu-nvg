#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# Host test of tools/cuda-sistema.sh and of the tree's lib/ (native/cuda/tools/tree_lib.sh): in a stand-in /usr/local, that
# CUDA is found under every name programs and builds use, that what a program opens is in the system and not in the person's
# folder, that nothing of the person's is touched, and that it all comes off.
set -uo pipefail
H=$(cd "$(dirname "$0")" && pwd -P); T=$(cd "$(mktemp -d)" && pwd -P); trap 'chmod -R u+w "$T"; rm -rf "$T"' EXIT; fails=0; n=0
t() { n=$((n + 1)); if "${@:2}"; then :; else fails=$((fails + 1)); echo "FAIL $1"; sed 's/^/     | /' "$T/out" | head -5; fi; }
O=$T/home/xnu-nvg-motores/xnu-nvg/build; V=$T/home/xnu-nvg-motores/xnu-nvg/vendor-local; S=$V/cuda-sdk; D=$V/620.85.02; P=$T/usr/local; L=$P/xnu-nvg-cuda; W=$P/paths.d/xnu-nvg-cuda
mkdir -p "$O/cuda-gen" "$S/bin" "$S/lib" "$S/include" "$D/32" "$D/firmware" "$P/lib" "$P/bin"
printf '%s\n' 'cuda 1' 'cudart 12' 'cublas 12' 'cufft 11' 'cupti 13' 'nvidia-ml 1' 'nvptxcompiler 1' 'nvcuvid 1' 'OpenCL 1' 'cudnn 9' > "$O/nvg-cuda-libs"
for l in cuda cudart cublas cufft cupti nvidia-ml nvptxcompiler nvcuvid OpenCL; do echo "$l" > "$O/lib$l.dylib"; done   # cuDNN was not brought
echo runtime > "$O/libnvg_vulkan.dylib"; echo "cuda by its bare name" > "$O/libcuda.so.1"; echo modules > "$O/nvg-closure-620.85.02.manifest"; echo modules > "$O/nvg-optional-cudart.manifest"; echo object > "$O/x.o"
echo NVIDIA > "$D/libcuda.so.620.85.02"; ln -s libcuda.so.620.85.02 "$D/libcuda.so.1"; echo firmware > "$D/firmware/gsp.bin"; echo 32 > "$D/32/libGL.so.1"
for b in nvcc nvidia-smi ptxas; do printf '#!/bin/sh\necho %s\n' $b > "$S/bin/$b"; chmod +x "$S/bin/$b"; done; echo header > "$S/include/cuda.h"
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

# ---- the system. sudo is a stand-in that notes it was asked, and so are Apple's tools that name and sign a library
mkdir "$T/fake"; printf '#!/bin/sh\necho "$*" >> "%s/sudo"\nchmod -R u+w "%s"\nexec "$@"\n' "$T" "$P" > "$T/fake/sudo"
printf '#!/bin/sh\necho "$2 ${3##*/}" >> "%s/ids"\n' "$T" > "$T/fake/install_name_tool"; printf '#!/bin/sh\n[ ! -e "%s/no-sign" ]\n' "$T" > "$T/fake/codesign"; chmod +x "$T/fake/"*
sis() { rm -f "$T/ids"; PATH="$T/fake:$PATH" NVG_CUDA_PREFIX=$P bash "$H/cuda-sistema.sh" "$@" > "$T/out" 2>&1; rc=$?; }
what() { (cd "$1" && find . ! -type d | sort | while read -r f; do echo "$f $(readlink "$f")"; done); }   # every file and link, and where it leads
inside() { case $(realpath "$1") in "$2"/*) ;; *) false ;; esac; }
sis estado; t "before: it says it is not there" eval '[ $rc = 1 ] && grep -q "xnvg cuda" "$T/out"'
echo mine > "$P/bin/ollama"; echo brew > "$P/lib/libomp.dylib"; ln -s /Applications/Ollama.app/x "$P/bin/ollama2"; mine=$(what "$P")
for l in cuda nvcuvid; do ln -s "$O/lib$l.dylib" "$P/lib/lib$l.so.1"; done   # what the installer left until now
before=$(what "$P"); tree=$(what "$S")
sis poner "$S"
t "it is put" eval '[ $rc = 0 ] && [ ! -e "$T/sudo" ]'
t "/usr/local/cuda, as on Linux" eval '[ -d "$P/cuda/include" ] && [ -x "$P/cuda/bin/ptxas" ] && is "$P/cuda/lib/libcudadevrt.a" archive && is "$P/cuda/lib64/libcudart.12.dylib" cudart'
t "nvidia-smi in the PATH, and nvcc in that of every new Terminal" eval '[ "$("$P/bin/nvidia-smi")" = nvidia-smi ] && is "$W" "$P/cuda/bin" && [ -z "$(find "$W" ! -perm -044)" ]'
# CMake (find_package(CUDA)), many a Makefile and Python take the toolkit to be where the nvcc of the PATH is
n1=$(PATH=$P/bin:/usr/bin:/bin:$(cat "$W" 2>/dev/null); command -v nvcc); t "CUDA is where nvcc is" eval '[ "$("$n1")" = nvcc ] && is "${n1%/bin/nvcc}/include/cuda.h" header'
t "a library by each name programs ask the system for: macOS's and Linux's, with the version and without" eval '(for x in libcudart.dylib libcudart.12.dylib libcudart.so libcudart.so.12; do is "$P/lib/$x" cudart || exit 1; done)'
t "each with its own version" eval 'is "$P/lib/libcuda.so.1" cuda && is "$P/lib/libcufft.so.11" cufft && is "$P/lib/libcupti.13.dylib" cupti && is "$P/lib/libnvidia-ml.so.1" nvidia-ml'
t "the links of before are now these" eval 'case $(readlink "$P/lib/libcuda.so.1") in "$P/cuda/lib/"*) ;; *) false ;; esac'
t "OpenCL by its Linux name alone: macOS has its own" eval 'is "$P/lib/libOpenCL.so.1" OpenCL && [ ! -L "$P/lib/libOpenCL.dylib" ]'
t "the PTX compiler is the tree's own business, and so are the static names" eval '! ls "$P/lib" "$P/bin" | grep -qE "nvptxcompiler|_static"'
t "nothing of the person's changed" eval 'is "$P/bin/ollama" mine && is "$P/lib/libomp.dylib" brew && [ "$(readlink "$P/bin/ollama2")" = /Applications/Ollama.app/x ]'
# what a program opens: macOS lets an app of its own sandbox read it in /Library, and not in anybody's folder
t "a library leads to the system's copy, by whatever name" eval '(for x in lib/libcuda.so.1 cuda/lib/libcuda.dylib cuda/lib/libcudart_static.dylib cuda/lib64/libcublas.so.12; do inside "$P/$x" "$L" || exit 1; done)'
r=$(dirname "$(realpath "$P/lib/libcuda.so.1")")
t "with its runtime next to it, and NVIDIA's files where that one looks for them" eval 'is "$r/libnvg_vulkan.dylib" runtime && is "$r/libcuda.so.1" "cuda by its bare name" && is "$r/nvg-optional-cudart.manifest" modules && is "$r/../vendor-local/620.85.02/libcuda.so.1" NVIDIA'
t "and nothing that is not used: what is left of building it, NVIDIA's 32-bit libraries, the card's firmware" eval '[ -d "$L" ] && ! find "$L" | grep -qE "x\.o$|cuda-gen|/32|firmware"'
t "anybody may read it, and only who installs may change it" eval '[ -d "$L" ] && [ -z "$(find "$L" ! -type l \( -perm -020 -o -perm -002 -o ! -perm -004 \))" ] && [ -z "$(find "$L" -type d ! -perm -005)" ]'
t "each library says it is where programs find it" eval 'grep -qx "$P/cuda/lib/libcudart.12.dylib libcudart.dylib" "$T/ids" && grep -qx "$P/cuda/lib/libcuda.1.dylib libcuda.dylib" "$T/ids"'
t "the tree is as it was" [ "$(what "$S" | grep -v nvg-antes)" = "$tree" ]
mv "$T/home" "$T/away"; t "a program does not need the tree" eval 'is "$P/lib/libcudart.so.12" cudart && is "$P/cuda/lib/libcublas.12.dylib" cublas && is "$r/../vendor-local/620.85.02/libcuda.so.620.85.02" NVIDIA'
sis estado; t "and without it the state says what is missing: the compiler" eval '[ $rc = 1 ] && grep -q "nvcc" "$T/out"'; mv "$T/away" "$T/home"
placed=$(what "$P"); sis poner "$S"; t "putting it again changes nothing" eval '[ $rc = 0 ] && [ "$(what "$P")" = "$placed" ] && [ ! -e "$T/ids" ]'
sis estado; t "it says it is there" eval '[ $rc = 0 ] && grep -q "$S" "$T/out"'
# the tree is built again
echo "cudart, newer" > "$O/libcudart.dylib"; sis estado; t "when the tree has newer libraries than the system it says so" eval '[ $rc = 1 ] && grep -q "instalar" "$T/out" && is "$P/lib/libcudart.dylib" cudart'
: > "$T/no-sign"; sis poner "$S"; t "if they cannot be prepared, the ones there were stay, whole" eval '[ $rc = 1 ] && [ "$(what "$P")" = "$placed" ] && is "$P/lib/libcudart.dylib" cudart && is "$r/libnvg_vulkan.dylib" runtime'; rm "$T/no-sign"
sis poner "$S"; t "putting it again brings them" eval '[ $rc = 0 ] && is "$P/lib/libcudart.dylib" "cudart, newer" && [ "$(what "$P")" = "$placed" ]'
echo "modules, more" > "$O/nvg-optional-cudart.manifest"; sis poner "$S"; t "and when what they load changes, too" is "$r/nvg-optional-cudart.manifest" "modules, more"
# a library that is no longer in the tree, and a tree of another folder
sed -i.x 's/cupti 13/cupti 12/' "$O/nvg-cuda-libs"; bash "$H/../native/cuda/tools/tree_lib.sh" "$O" "$S"; sis poner "$S"
t "when a library changes version the old name goes" eval 'is "$P/lib/libcupti.so.12" cupti && [ ! -L "$P/lib/libcupti.so.13" ]'
mkdir -p "$T/other"; cp -R "$T/home/xnu-nvg-motores/xnu-nvg" "$T/other/"; S2=$T/other/xnu-nvg/vendor-local/cuda-sdk; bash "$H/../native/cuda/tools/tree_lib.sh" "$T/other/xnu-nvg/build" "$S2"; sis poner "$S2"
t "another tree of ours takes its place" eval '[ $rc = 0 ] && [ "$P/cuda/bin" -ef "$S2/bin" ]'
echo notes > "$P/cuda/notes.txt"; sis poner "$S"; t "a file of the person's in there stays" eval '[ $rc = 0 ] && is "$P/cuda/notes.txt" notes && [ "$P/cuda/bin" -ef "$S/bin" ]'; rm "$P/cuda/notes.txt"
rm "$P/lib/libcudart.so.12"; sis estado; t "a link that is missing is said" eval '[ $rc = 1 ] && grep -q "libcudart.so.12" "$T/out"'
sis poner "$S"; rm "$W"; sis estado; t "and so is what puts nvcc in the PATH" eval '[ $rc = 1 ] && grep -q "$W" "$T/out"'
sis poner "$S"; t "which comes back by itself" eval '[ $rc = 0 ] && is "$W" "$P/cuda/bin" && [ ! -e "$T/ids" ]'
sis poner "$S"; sis volver
t "the way back leaves what there was, the links the installer put before included" eval '[ $rc = 0 ] && [ "$(what "$P")" = "$before" ] && [ ! -e "$P/cuda" ] && [ ! -e "$L" ] && [ ! -e "$S/nvg-antes" ]'
sis volver; t "and going back twice changes nothing" eval '[ $rc = 0 ] && [ "$(what "$P")" = "$before" ]'
# what was put when /usr/local/cuda was itself a link to the tree, and the libraries were the tree's
sis poner "$S"; rm -r "$P/cuda" "$L" "$W"; ln -s "$S" "$P/cuda"; ln -s "$P/cuda/bin/nvcc" "$P/bin/nvcc"; sis estado; t "CUDA put by a version of before: it says what to do" eval '[ $rc = 1 ] && grep -q "xnvg cuda" "$T/out"'
sis poner "$S"; t "and putting it leaves it as it is now" eval '[ $rc = 0 ] && [ ! -L "$P/cuda" ] && [ "$(what "$P" | grep -v cupti)" = "$(echo "$placed" | grep -v cupti)" ]'
rm -r "$P/cuda" "$L" "$W"; ln -s "$S" "$P/cuda"; ln -s "$P/cuda/bin/nvcc" "$P/bin/nvcc"; sis quitar; t "or taking it off" eval '[ $rc = 0 ] && [ "$(what "$P")" = "$mine" ] && is "$S/bin/nvcc" "$(printf "#!/bin/sh\necho nvcc")"'
sis poner "$S"; sis quitar
t "taking it off leaves what was the person's, without our old links" eval '[ $rc = 0 ] && [ "$(what "$P")" = "$mine" ] && is "$P/bin/ollama" mine && is "$P/lib/libomp.dylib" brew'
t "and the tree" is "$S/lib/libcudart.dylib" "cudart, newer"
sis quitar; t "taking it off twice is no error" eval '[ $rc = 0 ] && [ "$(what "$P")" = "$mine" ]'

# ---- what is somebody else's
echo other > "$P/bin/nvcc"; echo other > "$P/bin/nvidia-smi"; echo other > "$P/lib/libcudart.dylib"; ln -s /opt/x/libcublas.so "$P/lib/libcublas.so"
sis poner "$S"
t "a program or library of the person's by one of those names stays, and it is said" eval '[ $rc = 0 ] && is "$P/bin/nvidia-smi" other && is "$P/bin/nvcc" other && is "$P/lib/libcudart.dylib" other && [ "$(readlink "$P/lib/libcublas.so")" = /opt/x/libcublas.so ] && grep -q "$P/bin/nvcc" "$T/out" && grep -q "$P/lib/libcublas.so" "$T/out"'
t "the rest is put" is "$P/lib/libcudart.so.12" "cudart, newer"
sis estado; t "and the state names them" eval '[ $rc = 0 ] && grep -q "$P/bin/nvidia-smi" "$T/out"'
sis quitar; t "taking it off leaves them" eval 'is "$P/bin/nvcc" other && is "$P/lib/libcudart.dylib" other && [ -L "$P/lib/libcublas.so" ] && [ ! -e "$P/cuda" ]'
rm -f "$P/bin/nvcc" "$P/bin/nvidia-smi" "$P/lib/libcudart.dylib" "$P/lib/libcublas.so"
mkdir "$P/cuda"; echo NVIDIA > "$P/cuda/version.txt"; before=$(what "$P"); sis poner "$S"
t "with a CUDA of the person's in /usr/local/cuda nothing is put, and it is said" eval '[ $rc = 3 ] && [ "$(what "$P")" = "$before" ] && [ ! -e "$L" ] && is "$P/cuda/version.txt" NVIDIA && grep -q "$P/cuda" "$T/out"'
sis quitar; t "nor taken off" is "$P/cuda/version.txt" NVIDIA
rm -r "$P/cuda"; ln -s /opt/cuda-12 "$P/cuda"; sis poner "$S"; t "nor when it is a link of the person's" eval '[ $rc = 3 ] && [ "$(readlink "$P/cuda")" = /opt/cuda-12 ]'; rm "$P/cuda"
sis poner "$T/home"; t "a folder that is no tree is refused" eval '[ $rc = 2 ] && [ ! -e "$P/cuda" ]'
sis; t "how to use it" eval '[ $rc = 2 ] && grep -q "poner" "$T/out"'

# ---- the first time in a Mac: /usr/local with nothing, and only root writes there
rm -rf "$P"; mkdir -p "$P"
if [ "$(id -u)" != 0 ]; then
  chmod a-w "$P"; sis poner "$S"; t "without permission it asks for it once, and puts it all" eval '[ $rc = 0 ] && [ "$(wc -l < "$T/sudo" | tr -d " ")" = 1 ] && is "$P/lib/libcudart.so.12" "cudart, newer" && [ -x "$P/bin/nvidia-smi" ] && is "$W" "$P/cuda/bin"'
else sis poner "$S"; t "an empty /usr/local" eval '[ $rc = 0 ] && is "$P/lib/libcudart.so.12" "cudart, newer" && [ -x "$P/bin/nvidia-smi" ] && is "$W" "$P/cuda/bin"'; fi
# ---- a Mac without Command Line Tools: the package carries it compiled, NVIDIA's files come apart
rm -rf "$P" "$T/pkg" "$T/nv"; mkdir -p "$P"; [ -d "$T/away" ] && [ ! -d "$T/home" ] && mv "$T/away" "$T/home"
bash "$H/../native/cuda/tools/tree_lib.sh" "$O" "$S" > /dev/null; echo ngx > "$O/libnvg_ngx_probe.so"
D=$(cd "$O/.." && pwd)/vendor-local/620.85.02; echo dlss > "$D/libnvidia-ngx-dlss.so.1"; echo twin > "$D/libcuda.so.620.85.02.nvgx"; echo 'M x libnvidia-ngx-dlss.so.1 1 aa' > "$O/nvg-optional-dlss.manifest"
sis empaquetar "$S" "$T/pkg/cuda"; t "packaged: ours alone" eval '[ $rc = 0 ] && [ -f "$T/pkg/cuda/runtime/libnvg_vulkan.dylib" ] && [ ! -d "$T/pkg/cuda/vendor-local" ] && ! grep -rqx NVIDIA "$T/pkg/cuda" && [ ! -e "$T/pkg/cuda/runtime/libnvg_ngx_probe.so" ]'
t "packaged: asks for nothing that NVIDIA's .run and the toolkit do not give" eval '! grep -qE "dlss|nvgx|libnvg_" "$T/pkg/cuda/NVIDIA.sha256" && [ ! -e "$T/pkg/cuda/runtime/nvg-optional-dlss.manifest" ]'
t "packaged: says which of NVIDIA's files it needs, by content" eval 'grep -q " vendor-local/620.85.02/libcuda.so.620.85.02$" "$T/pkg/cuda/NVIDIA.sha256" && grep -q "^vendor-local/620.85.02/libcuda.so.1 libcuda.so.620.85.02$" "$T/pkg/cuda/NVIDIA.links"'
NVG_CUDA_CON_NVIDIA=1; export NVG_CUDA_CON_NVIDIA; sis empaquetar "$S" "$T/pkg2/cuda"; unset NVG_CUDA_CON_NVIDIA
t "packaged complete: NVIDIA's files stay, with no links" eval '[ $rc = 0 ] && is "$T/pkg2/cuda/vendor-local/620.85.02/libcuda.so.620.85.02" NVIDIA && [ -z "$(find "$T/pkg2/cuda/vendor-local" -type l)" ]'
mkdir -p "$T/nv/vendor-local/620.85.02"; echo NVIDIA > "$T/nv/vendor-local/620.85.02/libcuda.so.620.85.02"; rm -rf "$T/home" "$O"
sis poner-hecho "$T/pkg/cuda" "$T/nv"; t "installed from the package, with no tree" eval '[ $rc = 0 ] && is "$P/lib/libcudart.dylib" "cudart, newer" && [ -x "$P/bin/nvidia-smi" ] && is "$L/vendor-local/620.85.02/libcuda.so.620.85.02" NVIDIA && is "$W" "$P/cuda/bin"'
sis estado; t "and it is whole" [ $rc = 0 ]
sis quitar; t "and it all comes off" eval '[ $rc = 0 ] && [ ! -e "$P/cuda" ] && [ ! -e "$P/lib/libcudart.dylib" ] && [ ! -e "$L" ]'
[ $fails = 0 ] && { echo "CUDA_SISTEMA PASS $n checks"; exit 0; }
echo "CUDA_SISTEMA FAIL $fails of $n"; exit 1
