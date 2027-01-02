#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# Host test of tools/xnvg-cuda: what it runs and what it says, on a stand-in toolkit tree. Nothing is downloaded and no
# compiler or GPU is needed: cmake, the tree's compiler and its ptxas are stand-ins that record what they were asked.
set -uo pipefail
# What the tools read from the environment is what each check gives them, not what the caller happens to have set
# (GitHub's job runs this with NVG_TOOLKIT_NO_EXTRAS=1, which is for its own setup step)
unset NVG_TOOLKIT_NO_EXTRAS NVG_TOOLKIT_NO_CUBLAS NVG_TOOLKIT_CUPTI NVG_CUDA_REBUILD NVG_CUDA_LLVM NVG_DRIVER_VERSION \
      NVG_JOBS NVG_GPU_OWNER GUIA_DIR MODELO RONDAS CAPAS CMAKE_B XNVG_REPO XNVG_REF LLAMA_REPO
cmake_real=$(command -v cmake || true)   # before this test's own goes in front
H=$(cd "$(dirname "$0")" && pwd); T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
V=$T/vendor; S=$V/cuda-sdk; mkdir -p "$S/bin" "$T/bin" "$T/empty"; : > "$S/toolchain.cmake"
printf '#!/bin/sh\nprintf "%%s\\n" "$@" > "%s/cc.argv"\n' "$T" > "$S/bin/nvg-cuda-clang++"
# NVIDIA's PTX compiler runs inside xnu-nvg's loader; when that refuses, the real ptxas ends like this
cat > "$S/bin/ptxas" <<EOF
#!/bin/sh
[ ! -e "$T/refused" ] || { [ "\${NVG_STDERR:-}" != 1 ] || echo "NVG_INPROC REFUSED the reason the loader gives" >&2; echo "ptxas: NVIDIA's PTX compiler is not available (100)" >&2; exit 1; }
echo "PTX compiler API 13.5"
EOF
printf '#!/bin/sh\nprintf "%%s\\n" "$@" > "%s/cmake.argv"\nprintf "%%s\\n" "$CMAKE_TOOLCHAIN_FILE" > "%s/cmake.env"\n' "$T" "$T" > "$T/bin/cmake"
chmod +x "$S/bin/nvg-cuda-clang++" "$S/bin/ptxas" "$T/bin/cmake"
export PATH="$T/bin:$PATH" NVG_VENDOR_ROOT="$V"
X=$H/xnvg-cuda; fails=0; n=0
run() { rm -f "$T"/*.argv "$T/cmake.env"; "$@" > "$T/out" 2> "$T/err"; rc=$?; }
t() { n=$((n + 1)); if "${@:2}"; then :; else fails=$((fails + 1)); echo "FAIL $1 (rc=$rc)"; sed 's/^/     | /' "$T/out"; sed 's/^/     ! /' "$T/err"; fi; }
no() { ! "$@"; }

run "$X" cmake -B build -DOPTION=1
t "cmake runs with the arguments it was given" eval '[ "$(tr "\n" " " < "$T/cmake.argv")" = "-B build -DOPTION=1 " ]'
t "and with the tree's toolchain file" eval '[ "$(cat "$T/cmake.env")" = "$S/toolchain.cmake" ]'
t "and nothing to say when the PTX compiler runs" eval '[ "$rc" = 0 ] && [ ! -s "$T/err" ]'
run "$X" c++ -O2 -c k.cu
t "c++ is the tree's CUDA compiler" eval '[ "$(tr "\n" " " < "$T/cc.argv")" = "-O2 -c k.cu " ]'
run "$X" env
t "env gives a Makefile nvcc, CUDA_HOME, CUDA_PATH and the toolchain file" eval 'grep -q "CUDA_HOME=.$S. CUDA_PATH=.$S. CMAKE_TOOLCHAIN_FILE=.$S/toolchain.cmake. PATH=.$S/bin" "$T/out"'
NVG_VENDOR_ROOT=$T/empty run "$X" cmake -B build
t "without a tree it says to run setup, and runs nothing" eval '[ "$rc" != 0 ] && grep -q "setup" "$T/err" && [ ! -e "$T/cmake.argv" ]'

: > "$T/refused"
run "$X" cmake -B build
t "when the PTX compiler does not start, cmake is told so first, with the reason ptxas gives" eval 'grep -q "ptxas" "$T/err" && grep -q "the reason the loader gives" "$T/err"'
t "and still runs" eval '[ "$rc" = 0 ] && [ -e "$T/cmake.argv" ]'
run "$X" test
t "test stops before compiling anything and gives the reason too" eval '[ "$rc" != 0 ] && grep -q "the reason the loader gives" "$T/err" && [ ! -e "$T/cmake.argv" ]'

# setup, in stand-in checkouts: the steps it runs are stand-ins that only note their name, and uname, id and xcrun say
# "an Intel Mac, not root, with Apple's tools". Two things are as in the real ones, because setup has to fit them:
# tools/toolchain.sh keeps its tools in the checkout's own vendor-local, and the loader built into the checkout's build/
# looks for NVIDIA's driver in the checkout's vendor-local (native/inproc/nvg_loader.c), so the tree's ptxas starts
# only when the driver that setup prepared can be found from there.
checkout() {  # checkout DIR
  mkdir -p "$1/tools" "$1/native/cuda/tools"; cp "$X" "$1/tools/xnvg-cuda"; cp "$H/cuda-sistema.sh" "$1/tools/"; echo 'VULKAN_TAG="v0"' > "$1/tools/build-independent.sh"
  cp "$H/../native/cuda/tools/"*.lock "$1/native/cuda/tools/" 2>/dev/null
  cat > "$1/tools/toolchain.sh" <<EOF
echo toolchain >> "$T/steps"; LLVM_CONFIG=$T/bin/llvm-config
mkdir -p "\$(cd "\$(dirname "\${BASH_SOURCE[0]}")/.." && pwd -P)/vendor-local/toolchain"
EOF
  cat > "$1/prepare_driver.py" <<EOF
import os, sys
open("$T/steps", "a").write("driver\n")
d = sys.argv[sys.argv.index("--dest") + 1]; os.makedirs(d); open(d + "/libcuda.so.620.85.02", "w").close()
EOF
  # the toolkit step brings a library only when the test says so
  cat > "$1/tools/cuda-toolkit.sh" <<EOF
echo toolkit >> "$T/steps"
[ ! -e "$T/new-library" ] || : > "\$1/libcufft.so.11"
EOF
  cat > "$1/native/build_inproc.sh" <<EOF
echo loader >> "$T/steps"; r=\$(cd "\$(dirname "\$0")/.." && pwd -P); mkdir -p "\$r/build"
for f in libnvg_vulkan.dylib nvg-closure-620.85.02.manifest nvg-optional-cudart.manifest nvg-optional-nvfatbin.manifest nvg-optional-ptxjit.manifest; do : > "\$r/build/\$f"; done
[ ! -e "$T/newer" ] || echo newer > "\$r/build/libnvg_vulkan.dylib"
EOF
  # the tree goes next to the driver the step was given, and its ptxas runs through the loader of the checkout's build
  cat > "$1/native/cuda/build_cuda_dylib.sh" <<EOF
echo dylibs >> "$T/steps"; r=\$(cd "\$(dirname "\$0")/../.." && pwd -P); s=\$(dirname "\$NVG_DRIVER_DIR")/cuda-sdk; mkdir -p "\$s/bin"
echo "\$NVG_CUDA_CLANG" > "$T/dylibs-clang"
cp "$S/bin/nvg-cuda-clang++" "\$s/bin/"; : > "\$s/toolchain.cmake"
printf '#!/bin/sh\n[ -e "%s/vendor-local/620.85.02/libcuda.so.620.85.02" ] || { echo "NVG_INPROC REFUSED open %s/build/../vendor-local/620.85.02: No such file or directory" >&2; exit 1; }\necho "PTX compiler API 13.5"\n' "\$r" "\$r" > "\$s/bin/ptxas"
cp "\$s/bin/ptxas" "\$s/bin/fatbinary"; chmod +x "\$s/bin/ptxas" "\$s/bin/fatbinary"
printf '#!/bin/sh\n' > "\$s/bin/nvcc"; chmod +x "\$s/bin/nvcc"; printf '%s\n' "cuda 1" "cudart 12" > "\$r/build/nvg-cuda-libs"
for l in cuda cudart; do echo "@rpath/lib\$l.dylib" > "\$r/build/lib\$l.dylib"; done; bash "$H/../native/cuda/tools/tree_lib.sh" "\$r/build" "\$s"
EOF
}
M=$T/mac; mkdir -p "$M"
printf '#!/bin/sh\ncase $1 in -s) echo Darwin ;; -m) echo x86_64 ;; esac\n' > "$M/uname"
printf '#!/bin/sh\necho 501\n' > "$M/id"; printf '#!/bin/sh\nexit 0\n' > "$M/xcrun"
# what setup downloads: curl leaves a file that holds its name, shasum answers for it with the hash the tool pins next to
# that name, tar unpacks the program setup looks for, and git clone leaves the headers
cat > "$M/curl" <<EOF
#!/bin/sh
while [ \$# -gt 1 ]; do [ "\$1" != -o ] || o=\$2; shift; done
echo "\${1##*/}" >> "$T/downloads"; echo "\${1##*/}" > "\$o"
EOF
cat > "$M/shasum" <<EOF
#!/bin/sh
echo "\$(grep -A1 "/\$(cat "\$3") " "$X" | grep -oE '[0-9a-f]{64}' | head -1)  \$3"
EOF
cat > "$M/tar" <<EOF
#!/bin/sh
case \$(cat "\$2") in
LLVM*) p=\$(cat "\$2"); p=\${p%.tar.xz}/bin/clang++ ;;
cmake*) p=cmake-3.31.8-macos-universal/CMake.app/Contents/bin/cmake ;;
micromamba*) p=bin/micromamba ;;
esac
mkdir -p "\$4/\${p%/*}"; : > "\$4/\$p"
[ "\$p" != bin/micromamba ] || { cp "$T/micromamba" "\$4/\$p"; chmod +x "\$4/\$p"; }
EOF
cat > "$T/micromamba" <<EOF
#!/bin/sh
printf '%s\n' "\$@" > "$T/mamba.argv"; echo "\$HOME" > "$T/mamba.home"; echo run >> "$T/mamba.runs"
while [ \$# -gt 1 ]; do [ "\$1" != -p ] || d=\$2; shift; done
mkdir -p "\$d/bin"; : > "\$d/bin/clang-23"; chmod +x "\$d/bin/clang-23"
[ ! -e "$T/mamba-fail" ] || { echo "critical libmamba Found incorrect downloads. Aborting"; exit 1; }
EOF
cat > "$M/git" <<EOF
#!/bin/sh
for d; do :; done; echo "\${d##*/}" >> "$T/downloads"; mkdir -p "\$d/include"
EOF
# a stand-in library holds its install name, and this is what works on it
printf '#!/bin/sh\necho "$2" > "$3"\n' > "$M/install_name_tool"; printf '#!/bin/sh\necho "$2:"; cat "$2"\n' > "$M/otool"
printf '#!/bin/sh\nfor f; do :; done; echo "$f" >> "%s/signed"\n' "$T" > "$M/codesign"
chmod +x "$M"/*
rm -f "$T/refused"
setup() { local r=$1; shift; rm -f "$T/steps" "$T/downloads"; PATH="$M:$PATH" run env "$@" "$r/tools/xnvg-cuda" setup; steps=$(cat "$T/steps" 2>/dev/null | tr '\n' ' '); got=$(cat "$T/downloads" 2>/dev/null | tr '\n' ' '); }

# everything kept in a folder named with NVG_VENDOR_ROOT, where LLVM, CMake and the Vulkan headers already are
R=$T/repo; V2=$T/v2; W2=$V2/cuda-build; checkout "$R"
mkdir -p "$W2/LLVM-23.1.7-macOS-X64/bin" "$W2/cmake-3.31.8-macos-universal/CMake.app/Contents/bin" "$V2/Vulkan-Headers/include"
: > "$W2/LLVM-23.1.7-macOS-X64/bin/clang++"; chmod +x "$W2/LLVM-23.1.7-macOS-X64/bin/clang++"; : > "$W2/cmake-3.31.8-macos-universal/CMake.app/Contents/bin/cmake"
setup "$R" NVG_VENDOR_ROOT="$V2"
t "setup from nothing: the build tools, NVIDIA's driver, the toolkit, the loader and the tree, in that order, and its PTX compiler starts (ran: $steps)" eval '[ "$rc" = 0 ] && [ "$steps" = "toolchain driver toolkit loader dylibs " ] && grep -q "SETUP OK" "$T/out" && [ -z "$got" ]'
t "the checkout's vendor-local then leads to the folder named, where the loader of its build looks for the driver" eval '[ "$(cd "$R/vendor-local" 2>/dev/null && pwd -P)" = "$(cd "$V2" && pwd -P)" ]'
setup "$R" NVG_VENDOR_ROOT="$V2"
t "setup again, with everything there: the loader is not built again (ran: $steps)" eval '[ "$rc" = 0 ] && [ "$steps" = "toolkit dylibs " ]'
: > "$T/new-library"
setup "$R" NVG_VENDOR_ROOT="$V2"
t "setup when the toolkit step brings a library the loader was built without: the loader is built again, for its manifest (ran: $steps)" eval '[ "$rc" = 0 ] && [ "$steps" = "toolkit toolchain loader dylibs " ]'
rm -f "$T/new-library"
setup "$R" NVG_VENDOR_ROOT="$V2" NVG_CUDA_REBUILD=1
t "setup with NVG_CUDA_REBUILD=1, with everything there: the loader is built again, from this checkout's sources as they are now (ran: $steps)" eval '[ "$rc" = 0 ] && [ "$steps" = "toolkit toolchain loader dylibs " ]'
setup "$R" NVG_VENDOR_ROOT="$V2"
t "and the setup after that one leaves it alone again (ran: $steps)" eval '[ "$rc" = 0 ] && [ "$steps" = "toolkit dylibs " ]'
echo 'int changed;' > "$R/native/vfd.c"; setup "$R" NVG_VENDOR_ROOT="$V2"
t "setup in a checkout that was brought up to date and whose loader's sources changed builds it again, without being told (ran: $steps)" eval '[ "$rc" = 0 ] && [ "$steps" = "toolkit toolchain loader dylibs " ]'
mkdir -p "$R/native/tests"; echo test > "$R/native/tests/test_x.c"; echo test > "$R/native/cuda/x.c"; setup "$R" NVG_VENDOR_ROOT="$V2"
t "but not for what is not in the loader: its tests and the libraries, which are always built (ran: $steps)" eval '[ "$rc" = 0 ] && [ "$steps" = "toolkit dylibs " ]'
rm "$R/build/nvg-cuda-source"; setup "$R" NVG_VENDOR_ROOT="$V2"
t "a loader of which it is not known what it was built from is built again (ran: $steps)" eval '[ "$rc" = 0 ] && [ "$steps" = "toolkit toolchain loader dylibs " ]'
setup "$R" NVG_VENDOR_ROOT="$V2"
t "and a checkout that prepares its own tree again has nothing to warn about" eval '[ ! -s "$T/err" ]'
# a second checkout whose vendor-local is a link, made by hand, to the same folder: it shares the driver and the tree
R4=$T/repo4; checkout "$R4"; ln -s "$V2" "$R4/vendor-local"
setup "$R4" -u NVG_VENDOR_ROOT
t "setup in a checkout that shares its vendor-local says that the tree was another checkout's and is now this one's (ran: $steps)" eval '[ "$rc" = 0 ] && grep -q "SETUP OK" "$T/out" && grep -q "$(cd "$R" && pwd -P)/build" "$T/err" && grep -q "$(cd "$R4" && pwd -P)/build" "$T/err"'

# a fresh checkout on a Mac where another checkout (~/xnu-nvg) has a vendor-local of its own, with a tree that others use
R2=$T/repo2; HM=$T/home; O2=$HM/xnu-nvg/vendor-local; checkout "$R2"
mkdir -p "$O2/620.85.02" "$O2/cuda-sdk/bin" "$O2/cuda-build/LLVM-19.1.7-macOS-X64/bin" "$O2/cuda-build/cmake-3.31.8-macos-universal/CMake.app/Contents/bin" "$O2/Vulkan-Headers/include"
: > "$O2/620.85.02/libcuda.so.620.85.02"; : > "$O2/cuda-build/LLVM-19.1.7-macOS-X64/bin/clang++"; : > "$O2/cuda-build/cmake-3.31.8-macos-universal/CMake.app/Contents/bin/cmake"
cp "$S/bin/nvg-cuda-clang++" "$S/bin/ptxas" "$O2/cuda-sdk/bin/"; : > "$O2/cuda-sdk/toolchain.cmake"
state() { (cd "$1" && find . | sort && find . -type f -exec cksum {} + | sort); }
before=$(state "$O2")
HOME="$HM" run env -u NVG_VENDOR_ROOT "$R2/tools/xnvg-cuda" cmake -B build
t "a checkout with no vendor-local of its own does not take another checkout's tree: it says to run setup" eval '[ "$rc" != 0 ] && grep -q "setup" "$T/err" && [ ! -e "$T/cmake.argv" ]'
setup "$R2" -u NVG_VENDOR_ROOT HOME="$HM"
t "and setup there prepares its own, downloads included, and its PTX compiler starts (ran: $steps; fetched: $got)" eval '[ "$rc" = 0 ] && grep -q "SETUP OK: $(cd "$R2" && pwd -P)/vendor-local/cuda-sdk" "$T/out" && [ "$steps" = "toolchain driver toolkit loader dylibs " ] && [ "$got" = "micromamba-2.10.0-1.tar.bz2 cmake-3.31.8-macos-universal.tar.gz Vulkan-Headers " ]'
t "leaving the other checkout's vendor-local as it was" eval '[ "$(state "$O2")" = "$before" ]'
HOME="$HM" run env -u NVG_VENDOR_ROOT "$R2/tools/xnvg-cuda" cmake -B build
t "after which cmake there runs with the checkout's own tree" eval '[ "$rc" = 0 ] && [ "$(cat "$T/cmake.env" 2>/dev/null)" = "$(cd "$R2" && pwd -P)/vendor-local/cuda-sdk/toolchain.cmake" ]'
R3=$T/repo3; checkout "$R3"; mkdir "$R3/vendor-local"
setup "$R3" NVG_VENDOR_ROOT="$T/v3"
t "a checkout with a vendor-local of its own refuses to keep everything in another folder, before doing anything: its programs would look for the driver in the first (ran: $steps; fetched: $got)" eval '[ "$rc" != 0 ] && [ -z "$steps$got" ] && [ ! -e "$T/v3" ] && grep -q "NVG_VENDOR_ROOT" "$T/err"'

# the clang that compiles CUDA: 23.1.7, which writes the code of every card there is, or the one NVG_CUDA_LLVM names, LLVM's
# own 19.1.7 or 20.1.7. LLVM publishes no 23.1.7 for Intel Macs; conda-forge does: the tool brings micromamba (by its hash)
# and has it install the packages of the list in the repository (each by its hash), all inside cuda-build. The tree keeps
# the choice (its llvm link) for its compiler, and one that was named, for a later setup
R5=$T/repo5; checkout "$R5"; L5=$(cd "$R5" && pwd -P)/vendor-local; tree5() { readlink "$L5/cuda-sdk/llvm" 2>/dev/null; }
LOCK=$H/../native/cuda/tools/llvm-23.1.7-osx-64.lock; C23=$L5/cuda-build/LLVM-23.1.7-macOS-X64
s5() { setup "$R5" -u NVG_VENDOR_ROOT HOME="$T/home5" "$@"; }
t "the list of clang 23.1.7: conda-forge packages for Intel Macs, each with its SHA-256, the compiler last" eval '[ "$(grep -Ec "^https://conda\.anaconda\.org/conda-forge/(osx-64|noarch)/[^#]*\.conda#sha256:[0-9a-f]{64}\$" "$LOCK")" = 13 ] && [ "$(grep -Evc "^#|^@EXPLICIT\$|^https://" "$LOCK")" = 0 ] && tail -1 "$LOCK" | grep -q "/clang-23-23\.1\.7-"'
touch "$T/mamba-fail"; s5
t "when a package does not arrive whole: setup stops there, shows what micromamba said, and leaves no half clang behind (ran: $steps; fetched: $got)" eval '[ "$rc" != 0 ] && [ -z "$steps" ] && [ "$got" = "micromamba-2.10.0-1.tar.bz2 " ] && grep -q "conda-forge" "$T/err" && cat "$T/out" "$T/err" | grep -q "incorrect downloads" && [ ! -e "$C23" ] && [ -z "$(tree5)" ]'
rm -f "$T/mamba-fail" "$T/mamba.runs"; s5
t "setup with no clang named brings 23.1.7 with the list of the repository, and it is the tree's (fetched: $got; tree: $(tree5))" eval '[ "$rc" = 0 ] && ! echo "$got" | grep -q "micromamba\|LLVM" && [ "$(tree5)" = "$C23" ] && [ -x "$C23/bin/clang++" ] && [ "$(cat "$T/dylibs-clang")" = "$C23/bin/clang++" ] && grep -Fxq "$(cd "$R5" && pwd -P)/native/cuda/tools/llvm-23.1.7-osx-64.lock" "$T/mamba.argv"'
t "micromamba keeps to cuda-build: its packages, its settings and its HOME, with no settings of the user (home: $(cat "$T/mamba.home" 2>/dev/null))" eval 'case $(cat "$T/mamba.home") in "$L5/cuda-build/"*) true ;; *) false ;; esac && grep -Fxq -- --no-rc "$T/mamba.argv" && grep -Fxq -- --no-env "$T/mamba.argv" && grep -q "^$L5/cuda-build/" <<< "$(grep -A1 -Fx -- -r "$T/mamba.argv" | tail -1)" && [ ! -e "$T/home5/.conda" ] && [ ! -e "$T/home5/.mamba" ]'
s5
t "setup again keeps it and does not run micromamba again (fetched: $got; runs: $(wc -l < "$T/mamba.runs" | tr -d " "))" eval '[ "$rc" = 0 ] && [ -z "$got" ] && [ "$(tree5)" = "$C23" ] && [ "$(wc -l < "$T/mamba.runs" | tr -d " ")" = 1 ]'
s5 NVG_CUDA_LLVM=20.1.7
t "NVG_CUDA_LLVM=20.1.7 downloads that one, and it becomes the tree's (fetched: $got; tree: $(tree5))" eval '[ "$rc" = 0 ] && [ "$got" = "LLVM-20.1.7-macOS-X64.tar.xz " ] && [ "$(tree5)" = "$L5/cuda-build/LLVM-20.1.7-macOS-X64" ]'
t "and the tree is put together and checked with it" eval '[ "$(cat "$T/dylibs-clang")" = "$L5/cuda-build/LLVM-20.1.7-macOS-X64/bin/clang++" ]'
s5
t "setup again without naming one keeps the one that was named (fetched: $got; tree: $(tree5))" eval '[ "$rc" = 0 ] && [ -z "$got" ] && [ "$(tree5)" = "$L5/cuda-build/LLVM-20.1.7-macOS-X64" ] && [ "$(cat "$T/dylibs-clang")" = "$L5/cuda-build/LLVM-20.1.7-macOS-X64/bin/clang++" ]'
s5 NVG_CUDA_LLVM=19.1.7; s5
t "19.1.7 too, when it is the one named (tree: $(tree5))" eval '[ "$rc" = 0 ] && [ -z "$got" ] && [ "$(tree5)" = "$L5/cuda-build/LLVM-19.1.7-macOS-X64" ]'
s5 NVG_CUDA_LLVM=21.1.8
t "a release there is no build of for Intel Macs is refused before doing anything, naming the three there are (ran: $steps; fetched: $got)" eval '[ "$rc" != 0 ] && [ -z "$steps$got" ] && grep -q "19\.1\.7" "$T/err" && grep -q "20\.1\.7" "$T/err" && grep -q "23\.1\.7" "$T/err" && [ "$(tree5)" = "$L5/cuda-build/LLVM-19.1.7-macOS-X64" ]'
rm "$L5/cuda-sdk/nvg-llvm"; s5
t "a tree of when 19.1.7 was the one it brought by itself moves to 23.1.7, and the other is not deleted (tree: $(tree5))" eval '[ "$rc" = 0 ] && [ "$(tree5)" = "$C23" ] && [ -e "$L5/cuda-build/LLVM-19.1.7-macOS-X64/bin/clang++" ]'
s5 NVG_CUDA_LLVM=20.1.7; rm "$L5/cuda-sdk/nvg-llvm"; s5
t "one with a clang that was asked for before there was a note of it keeps it (tree: $(tree5))" eval '[ "$rc" = 0 ] && [ "$(tree5)" = "$L5/cuda-build/LLVM-20.1.7-macOS-X64" ]'

# instalar: CUDA for every program of the Mac. What is put and where is cuda-sistema.sh's (it has a test of its own); what is seen
# here is that the system's libraries say where they are, so that what links with them needs no rpath, that the tree's stay as
# packages need them, what a later setup does, and the way back.
R6=$T/repo6; checkout "$R6"; P6=$T/local6; mkdir "$P6"; B6=$(cd "$R6" && pwd -P)/build; S6=$(cd "$R6" && pwd -P)/vendor-local/cuda-sdk
x6() { PATH="$M:$PATH" NVG_CUDA_PREFIX=$P6 run env -u NVG_VENDOR_ROOT HOME="$T/home6" "$R6/tools/xnvg-cuda" "$@"; }
x6 instalar; t "instalar without a tree says to run setup" eval '[ "$rc" != 0 ] && grep -q setup "$T/err" && [ ! -e "$P6/cuda" ]'
x6 setup; t "a tree that is not installed: its libraries are found by rpath, as packages need them" eval '[ "$rc" = 0 ] && [ "$(cat "$B6/libcudart.dylib")" = "@rpath/libcudart.dylib" ] && [ ! -e "$P6/cuda" ]'
x6 instalar
t "instalar puts CUDA where programs look for it" eval '[ "$rc" = 0 ] && [ "$P6/cuda/bin" -ef "$S6/bin" ] && [ -e "$P6/lib/libcuda.so.1" ]'
t "and each library carries there the path it is found at, and is signed again" eval '[ "$(cat "$P6/lib/libcudart.dylib")" = "$P6/cuda/lib/libcudart.12.dylib" ] && [ "$(cat "$P6/lib/libcuda.so.1")" = "$P6/cuda/lib/libcuda.1.dylib" ] && grep -q "/libcudart.dylib$" "$T/signed"'
t "and the tree, used by its own path, is as it was" [ "$(cat "$B6/libcudart.dylib")" = "@rpath/libcudart.dylib" ]
GITHUB_PATH=$T/gh-path x6 instalar; t "on GitHub the next steps are no new Terminal: nvcc is put in the PATH of theirs" eval '[ "$rc" = 0 ] && [ "$(cat "$T/gh-path")" = "$P6/cuda/bin" ]'
rm -f "$T/signed"; x6 instalar; t "instalar again changes nothing" eval '[ "$rc" = 0 ] && [ ! -e "$T/signed" ]'
x6 setup; t "nor does a later setup, and there is nothing to put" eval '[ "$rc" = 0 ] && [ ! -e "$T/signed" ] && ! grep -q "instalar" "$T/out"'
: > "$T/newer"; NVG_CUDA_REBUILD=1 x6 setup; rm "$T/newer"
t "one that builds something newer leaves programs with what they had, and says how to give it to them" eval '[ "$rc" = 0 ] && grep -q "xnvg-cuda instalar" "$T/out" && [ ! -s "$(dirname "$(realpath "$P6/lib/libcuda.dylib")")/libnvg_vulkan.dylib" ]'
x6 instalar; t "which is instalar" eval '[ "$rc" = 0 ] && grep -q newer "$(dirname "$(realpath "$P6/lib/libcuda.dylib")")/libnvg_vulkan.dylib"'
x6 desinstalar
t "desinstalar takes it off and leaves the tree as setup made it" eval '[ "$rc" = 0 ] && [ ! -e "$P6/cuda" ] && [ ! -L "$P6/lib/libcuda.so.1" ] && [ "$(cat "$B6/libcudart.dylib")" = "@rpath/libcudart.dylib" ]'
x6 desinstalar; t "and once more says there is nothing to take off" eval '[ "$rc" = 0 ] && grep -q "no está instalada" "$T/out"'
x6 setup; t "and setup does not put it back: it says how" eval '[ "$rc" = 0 ] && [ ! -e "$P6/cuda" ] && grep -q "xnvg-cuda instalar" "$T/out"'
mkdir "$P6/cuda"; x6 instalar; t "with somebody else's CUDA in its place nothing changes" eval '[ "$rc" != 0 ] && [ -z "$(ls "$P6/cuda")" ] && [ ! -e "$P6/lib/libcuda.so.1" ]'

# gpu: one command at a time on the card. Here the lock is a folder of the test, `log` (the system log) is a stand-in
# that prints what the test left in $T/xid, and the wait between two looks at the lock is the test's. Like the real one,
# it also returns what the `log` program itself left there ($T/log-own), unless the predicate leaves that process out.
G=$T/lock; cat > "$T/bin/log" <<EOF
#!/bin/sh
[ ! -e "$T/no-log" ] || exit 1
cat "$T/xid" 2>/dev/null
case "\$*" in *'process != "log"'*) ;; *) cat "$T/log-own" 2>/dev/null;; esac
exit 0
EOF
chmod +x "$T/bin/log"
gpu() { NVG_GPU_LOCK="$G" NVG_GPU_POLL="${poll:-0}" NVG_GPU_TRIES="${tries:-2}" run "$X" gpu "$@"; }
NVG_GPU_OWNER="thread A" gpu sh -c 'echo "ran $*"; cat "$NVG_GPU_LOCK/owner"; exit 7' x a b
t "gpu runs the command with its arguments and ends with its exit code" eval '[ "$rc" = 7 ] && grep -q "^ran a b$" "$T/out"'
t "while it runs the card is taken, in the name it was given and the command's" eval 'grep -q "^thread A: sh " "$T/out"'
t "and it is given back afterwards, also when the command fails" eval '[ ! -e "$G" ]'
mkdir "$G"; echo "another thread: its test" > "$G/owner"
gpu touch "$T/ran"
t "with the card taken it waits, then gives up naming who has it, and runs nothing" eval '[ "$rc" != 0 ] && grep -q "another thread: its test" "$T/err" && [ ! -e "$T/ran" ]'
t "and leaves the other's lock as it was" eval '[ "$(cat "$G/owner" 2>/dev/null)" = "another thread: its test" ]'
( sleep 1; rm -rf "$G" ) & poll=1 tries=8 gpu touch "$T/ran"; wait
t "when the card is given back while it waits, it runs" eval '[ "$rc" = 0 ] && [ -e "$T/ran" ] && [ ! -e "$G" ]'
gpu -t 1 sleep 6
t "a command over its time limit is stopped, and it says so" eval '[ "$rc" != 0 ] && grep -q "1 s" "$T/err" && [ ! -e "$G" ]'
echo "2026-12-23 01:02:03 kernel: (NVGRM) NVRM: Xid (PCI:0000:01:00): 31, pid=1, name=x" > "$T/xid"
gpu true
t "an Xid in the system log during the command is an error although the command ended well, and it shows the line" eval '[ "$rc" != 0 ] && grep -q "Xid (PCI:0000:01:00): 31" "$T/err"'
rm -f "$T/xid"; : > "$T/no-log"
gpu sh -c 'exit 3'
t "when the system log cannot be read it says that it could not look for Xid, and the command's result stands" eval '[ "$rc" = 3 ] && grep -q "Xid" "$T/err"'
rm -f "$T/no-log"
gpu true
t "and with a readable log and no Xid it has nothing to add" eval '[ "$rc" = 0 ] && [ ! -s "$T/err" ]'
# macOS notes every run of `log` in the system log, with its arguments: this line is from the Mac, left by somebody
# else's look for Xid while a command of ours ran. It names NVRM: Xid, and it is not an error of the card.
cat > "$T/log-own" <<'EOF'
2026-12-23 05:29:19.417063-0500 0x72127    Default     0x0                  49493  0    log: [com.apple.log:] log run noninteractively, parent: 49492 (bash), args: 'log' 'show' '--last' '2s' '--predicate' 'process == "kernel" AND eventMessage CONTAINS "NVRM: Xid"'
EOF
gpu true
t "somebody's search of the system log for Xid, noted there by macOS, is not an Xid" eval '[ "$rc" = 0 ] && [ ! -s "$T/err" ]'
echo "2026-12-23 01:02:03 kernel: (NVGRM) NVRM: Xid (PCI:0000:01:00): 31, pid=1, name=x" > "$T/xid"
gpu true
t "and a real one next to it still is, and is the line it shows" eval '[ "$rc" = 99 ] && grep -q "Xid (PCI:0000:01:00): 31" "$T/err" && no grep -q "log run" "$T/err"'
rm -f "$T/xid" "$T/log-own"
gpu
t "without a command it says how to use it, and takes nothing" eval '[ "$rc" != 0 ] && grep -q "gpu" "$T/err" && [ ! -e "$G" ]'

# test gpu: cmake and nvcc are stand-ins that leave, as the built example, a program that notes whether the card was
# taken when it ran.
printf '#!/bin/sh\n[ ! -d "$NVG_GPU_LOCK" ] || echo held >> "%s/held"\necho "CUDA_EXAMPLE PASS n=1"\n' "$T" > "$T/example"; chmod +x "$T/example"
cat > "$T/bin/cmake" <<EOF
#!/bin/sh
echo "\$*" >> "$T/cmake.all"
[ "\$1" != --build ] || { case \$2 in */sm120a) [ ! -e "$T/fail120" ] || exit 1 ;; esac; cp "$T/example" "\$2/example"; }
a=sm_75; for x; do [ "\$x" != -DCMAKE_CUDA_ARCHITECTURES=120a-real ] || a=sm_120a; done
while [ \$# -gt 1 ]; do [ "\$1" != -B ] || { mkdir -p "\$2"; echo " --cuda-gpu-arch=\$a " > "\$2/compile_commands.json"; }; shift; done
EOF
cat > "$S/bin/nvcc" <<EOF
#!/bin/sh
while [ \$# -gt 1 ]; do [ "\$1" != -o ] || cp "$T/example" "\$2"; shift; done
EOF
chmod +x "$S/bin/nvcc"
# The example built here is a stand-in, so what `test` asks otool about the real programs on a Mac (install name, where
# they look for the CUDA libraries) is left to the workflow that builds them: this check is told it is not on a Mac.
mkdir "$T/nomac"; printf '#!/bin/sh\necho Linux\n' > "$T/nomac/uname"; chmod +x "$T/nomac/uname"
PATH="$T/nomac:$PATH" NVG_GPU_LOCK="$G" NVG_GPU_POLL=0 NVG_GPU_TRIES=2 run "$X" test gpu
t "test gpu runs the example built with cmake and the one built with nvcc, each with the card taken" eval '[ "$rc" = 0 ] && grep -q "TEST GPU PASS" "$T/out" && [ "$(grep -c held "$T/held" 2>/dev/null)" = 2 ] && [ ! -e "$G" ]'
# test with a tree whose clang also writes sm_120a (setup with NVG_CUDA_LLVM=20.1.7): the example is built for the RTX 50
# series too, the way a project for those cards alone asks CMake for it. The tree's compiler is asked what it writes.
cat > "$S/bin/nvg-cuda-clang++" <<EOF
#!/bin/sh
for a; do [ "\$a" != --print-supported-cpus ] || { echo "  sm_90"; [ ! -e "$T/clang20" ] || { echo "  sm_120"; echo "  sm_120a"; }; exit 0; }; done
EOF
rm -f "$T/cmake.all"; PATH="$T/nomac:$PATH" run "$X" test
t "test with a clang that writes up to sm_90 builds the example for nothing newer" eval '[ "$rc" = 0 ] && grep -q "TEST COMPILADO" "$T/out" && no grep -q 120 "$T/cmake.all" "$T/out"'
: > "$T/clang20"; rm -f "$T/cmake.all"; PATH="$T/nomac:$PATH" run "$X" test
t "test with a clang that writes sm_120a also builds the example for it, asked as CMake projects do (120a-real), and says so" eval '[ "$rc" = 0 ] && grep -q -- "-B .*/sm120a .*-DCMAKE_CUDA_ARCHITECTURES=120a-real" "$T/cmake.all" && grep -q -- "--build .*/sm120a" "$T/cmake.all" && grep -q "TEST COMPILADO.*sm_120a" "$T/out"'
: > "$T/fail120"; PATH="$T/nomac:$PATH" run "$X" test
t "and when that build fails, test fails and names it" eval '[ "$rc" != 0 ] && grep -q "sm_120a" "$T/err" && no grep -q "TEST COMPILADO" "$T/out"'
rm -f "$T/clang20" "$T/fail120"

# the CMake file itself: what a project that names no architecture is compiled for, by the card that answers
if [ -n "$cmake_real" ]; then
  TC=$T/tc; mkdir -p "$TC/bin"; cp "$H/../native/cuda/tools/toolchain.cmake" "$TC/"
  printf '#!/bin/sh\n[ -e "%s/carta" ] || exit 1\ncat "%s/carta"\n' "$TC" "$TC" > "$TC/bin/__nvcc_device_query"; chmod +x "$TC/bin/__nvcc_device_query"
  echo "include($TC/toolchain.cmake)
message(STATUS \"arch=\${CMAKE_CUDA_ARCHITECTURES}=\")" > "$TC/ver.cmake"
  para() { rm -f "$TC/carta"; [ -z "$1" ] || echo "$1" > "$TC/carta"; shift; "$cmake_real" "$@" -P "$TC/ver.cmake" 2>&1; }
  t "with no card CMake compiles for sm_75, which every card runs, as nvcc does" eval 'para "" | grep -q "arch=75="'
  t "and so does native" eval 'para "" -DCMAKE_CUDA_ARCHITECTURES=native | grep -q "arch=75="'
  t "an older card takes its own, a newer one sm_90" eval 'para 89 | grep -q "arch=89=" && para 120 | grep -q "arch=90="'
  t "and what the project names wins" eval 'para "" -DCMAKE_CUDA_ARCHITECTURES=120 | grep -q "arch=120="'
fi

# probar-guia-cuda.sh: what the guide promises, with CUDA installed in a folder of the test and stand-ins for all it runs. The
# engines come from repositories of the test: git, asked for one of the authors' at the commit the script fixes, is given
# those. cmake leaves programs that say what the real ones say, on a card or without one.
PG=$H/probar-guia-cuda.sh; U=$T/guia; Q=$T/pre; GB=$T/guia-bin; GL=$T/guia-lock; mkdir -p "$Q/bin" "$GB" "$T/arbol/cuda-sdk/bin" "$T/src"; ln -s "$T/arbol/cuda-sdk" "$Q/cuda"
git_real=$(command -v git); : > "$T/shas"
fuente() {   # fuente NAME FILE CONTENT URL...: a repository of the test in place of those addresses
  local d=$T/src/$1; mkdir -p "$d/$(dirname "$2")"; [ -d "$d/.git" ] || "$git_real" init -q "$d"; printf '%s\n' "$3" > "$d/$2"
  "$git_real" -C "$d" add . && "$git_real" -C "$d" -c user.name=t -c user.email=t@t commit -qm x; "$git_real" -C "$d" config uploadpack.allowAnySHA1InWant true
  local u; for u in "${@:4}"; do echo "$u $d" >> "$T/urls"; done
}
fijo() { echo "$1 $("$git_real" -C "$T/src/$2" rev-parse HEAD)" >> "$T/shas"; }
de() { grep -oE "https://github.com/$1 [0-9a-f]{40}" "$PG" | cut -d' ' -f2; }   # the commit the script names for a repository
fuente llama.cpp ggml.c x https://github.com/ggml-org/llama.cpp; fijo "$(sed -n 's/^LLAMA_COMMIT=//p' "$H/cuda-llama.sh")" llama.cpp
fuente ollama go.mod x https://github.com/ollama/ollama; fijo "$(de ollama/ollama)" ollama; "$git_real" -C "$T/src/ollama" tag v9.1.0
for e in ggml-org/whisper.cpp leejet/stable-diffusion.cpp LostRuins/koboldcpp OpenNMT/CTranslate2 huggingface/candle; do
  fuente "$e" code.c x "https://github.com/$e"; fijo "$(de $e)" "$e"
done
for e in Niko1221/Strata simplexai-labs/PolyStrata; do
  d=${e#*/}; fuente $d engine/src/core/pinned.cu '#include <linux/mman.h>' "https://github.com/$e" "https://github.com/TheFormidable/$d"; fijo "$(de $e)" $d
  echo app > "$T/src/$d/app.txt"; fuente $d engine/src/core/pinned.cu '// a Mac has no linux/mman.h'; fijo "$(de TheFormidable/$d)" $d
done
cat > "$GB/git" <<EOF
#!/bin/bash
a=(); while read -r u d; do a+=(-c "url.\$d.insteadOf=\$u"); done < "$T/urls"
for x; do while read -r f l; do [ "\$x" != "\$f" ] || x=\$l; done < "$T/shas"; a+=("\$x"); done
exec "$git_real" "\${a[@]}"
EOF
cat > "$GB/otool" <<EOF
#!/bin/sh
[ "\$1" != -L ] || echo "	\$([ -e "$T/otro-sitio" ] && echo @rpath || echo "$Q/cuda/lib")/libcudart.12.dylib (compatibility version 0.0.0)"
EOF
printf '#!/bin/sh\n[ -e "%s/sin-nucleos" ] || echo ".target sm_120"\n' "$T" > "$GB/strings"
printf '#!/bin/sh\nexit 0\n' > "$GB/curl"
printf '#!/bin/sh\necho "Build cuda_12.9"\n' > "$Q/cuda/bin/nvcc"
cat > "$Q/bin/nvidia-smi" <<EOF
#!/bin/sh
case "\$*" in -L) [ -e "$T/card" ] || exit 9; echo "GPU 0: a card" ;; *temperature.gpu*) while cat "$T/temp"; do sleep 0.1; done ;; esac
EOF
cat > "$Q/bin/cmake" <<EOF
#!/bin/bash
echo "\${PWD##*/}: \$*" >> "$T/pedido"; env > "$T/entorno"
[ "\$1" = --build ] || exit 0
[ ! -e "$T/ensucia" ] || echo changed >> "\$(ls | grep -v build | head -1)"
prog() { mkdir -p "\$(dirname "\$1")"; printf '#!/bin/sh\nescondida() { [ "\$CUDA_VISIBLE_DEVICES" = -1 ]; }\n%s\n' "\$2" > "\$1"; chmod +x "\$1"; }
case \$PWD in
*/muestra) prog \$2/mi_motor 'escondida && echo "no CUDA-capable device is detected: 3" || echo "en la tarjeta: 3"' ;;
*/llama.cpp) prog build/bin/libggml-cuda.dylib :; prog build/bin/llama-bench 'echo "Available devices:"; escondida || echo "  CUDA0: a card (8151 MiB)"'
  prog build/bin/llama-completion 'echo "\$*" > "$T/llama.args"; [ ! -e "$T/calor" ] || { echo 75 > "$T/temp"; exec sleep 60; }; echo "offloaded 33/33 layers to GPU"; echo "        eval time = 1 ms (54.00 tokens per second)"' ;;
*/ollama) prog \$2/bin/llama-server 'echo "Available devices:"' ;;
*/strata) prog build/strata 'echo "  --gpu LIST  run on these GPUs"' ;;
*/whisper.cpp) prog build/ggml/src/libggml-cuda.dylib :; prog build/bin/whisper-cli 'echo "usage: whisper-cli" >&2' ;;
*/stable-diffusion.cpp) prog build/bin/sd-cli 'echo "Usage: sd-cli"' ;;
*/ctranslate2) prog build/libctranslate2.dylib :; prog build/cli/ct2-translator 'echo "--device DEVICE"' ;;
*/polystrata) prog build/strata-poly '[ ! -e "$T/no-abre" ] || kill -ABRT \$\$; echo "usage: strata-poly --model FILE.gguf" >&2; exit 2' ;;
esac
EOF
cat > "$Q/bin/go" <<EOF
#!/bin/bash
echo "\${PWD##*/}: go \$*" >> "$T/pedido"
printf '#!/bin/sh\n%s\n' 'case \$1 in serve) echo \$\$ > "$T/serve.pid"; echo "offloaded 33/33 layers to GPU"; exec sleep 60 ;; run) echo "eval rate:            53.00 tokens/s" >&2 ;; --version) echo "ollama version is 9" ;; esac' > ollama; chmod +x ollama
EOF
cat > "$Q/bin/make" <<EOF
#!/bin/bash
echo "\${PWD##*/}: make \$*" >> "$T/pedido"
[ "\${PWD##*/}" != koboldcpp ] || { : > koboldcpp_cublas.so; exit; }
printf '#!/bin/sh\n[ "\$CUDA_VISIBLE_DEVICES" = -1 ] && echo "no CUDA-capable device is detected: 3" || echo "en la tarjeta: 3"\n' > mi_motor; chmod +x mi_motor
EOF
cat > "$Q/bin/cargo" <<EOF
#!/bin/bash
echo "\${PWD##*/}: \${CUDA_COMPUTE_CAP:-the card} cargo \$*" >> "$T/pedido"; f=target/release/examples/cuda_basics; mkdir -p "\${f%/*}"
printf '#!/bin/sh\n[ "\$CUDA_VISIBLE_DEVICES" != -1 ] || { echo "CUDA_ERROR_NO_DEVICE" >&2; exit 1; }\necho "conv1d: [1]"\n' > \$f; chmod +x \$f
EOF
printf '#!/bin/sh\necho "<CDLL ./koboldcpp_cublas.so>"\n' > "$Q/bin/python3"
printf '#!/bin/sh\nprintf "#!/bin/sh\\n[ \\"\\$CUDA_VISIBLE_DEVICES\\" = -1 ] && echo \\"0 tarjetas, error 100\\" || echo \\"1 tarjetas, error 0\\"\\n" > hay_cuda; chmod +x hay_cuda\n' > "$Q/bin/cc"
printf '#!/bin/sh\n[ ! -e "%s/xid" ] || echo "kernel: NVRM: Xid (PCI:0000:01:00): 13, a fault"\n' "$T" > "$GB/log"
chmod +x "$GB/"* "$Q/bin/"* "$Q/cuda/bin/"*; echo 40 > "$T/temp"; : > "$T/modelo.gguf"
guia() { rm -f "$T/pedido"; GUIA_DIR="$U" NVG_CUDA_PREFIX="$Q" NVG_JOBS=3 NVG_GPU_LOCK="$GL" NVG_GPU_TRIES=1 NVG_GPU_POLL=0 MODELO="${modelo-$T/modelo.gguf}" PATH="$GB:$PATH" run bash "$PG" "$@"; pedido=$(cat "$T/pedido" 2>/dev/null); last=$(tail -1 "$U/resultado/estado.txt" 2>/dev/null | cut -d' ' -f2-); }
pide() { printf '%s\n' "$pedido" | grep -qxF -- "$1"; }
guia
t "the guide's own files and llama.cpp, by default; and with no card in this Mac the RTX 50 series is named (last: $last)" eval '[ "$rc" = 0 ] && [ "$last" = "FIN todo (sin usar la tarjeta)" ] && pide "muestra: -B build -DMI_MOTOR_CUDA=ON" && pide "muestra: -B sin" && pide "llama.cpp: -B build -DGGML_CUDA=ON -DGGML_METAL=OFF -DCMAKE_CUDA_ARCHITECTURES=120" && pide "llama.cpp: --build build --config Release -j 3"'
t "its files are the guide's, whole" eval '[ "$(cat "$U/muestra/suma.cu")" = "$(sed -n "/^\*\*.suma.cu.\*\*/,/^\`\`\`$/p" "$H/../docs/OTROS-MOTORES.md" | sed "1,3d;\$d")" ] && grep -q "^NVCC" "$U/muestra/Makefile" && grep -q "$Q/cuda/lib/libcuda.dylib" "$U/muestra/hay_cuda.c"'
t "each command sees what a new Terminal would: nothing of this project, and nvcc where 'instalar' leaves it, at the end of the PATH" eval 'no grep -q "^NVG_\|^GUIA_\|^DYLD_\|^CMAKE\|^CUDA" "$T/entorno" && grep -q "^HOME=$U/casa$" "$T/entorno" && grep -q "^PATH=$Q/bin:/usr/bin:/bin:.*:$Q/cuda/bin" "$T/entorno"'
guia whisper.cpp stable-diffusion.cpp koboldcpp ctranslate2 candle
t "the engines this project never touched are asked for with their own option for CUDA and no more (last: $last)" eval '[ "$rc" = 0 ] && pide "whisper.cpp: -B build -DGGML_CUDA=ON -DGGML_METAL=OFF -DCMAKE_CUDA_ARCHITECTURES=120" && pide "stable-diffusion.cpp: -B build -DSD_CUDA=ON -DGGML_METAL=OFF -DCMAKE_CUDA_ARCHITECTURES=120" && pide "koboldcpp: make -j3 LLAMA_CUBLAS=1 koboldcpp_cublas" && pide "ctranslate2: -B build -DWITH_CUDA=ON -DWITH_MKL=OFF -DWITH_ACCELERATE=ON -DOPENMP_RUNTIME=NONE -DCMAKE_CUDA_ARCHITECTURES=120" && pide "candle: 120 cargo build --release --features cuda -p candle-core --example cuda_basics" && [ "$(grep -c "su código, sin tocar$" "$T/out")" = 5 ]'
: > "$T/card"; guia gpu candle
t "with a card candle finds it by itself, and its example runs there (last: $last)" eval '[ "$rc" = 0 ] && [ "$last" = "FIN todo" ] && pide "candle: the card cargo build --release --features cuda -p candle-core --example cuda_basics" && grep -q "^conv1d:" "$T/out"'
guia llama.cpp ollama
t "with a card, llama.cpp is asked for CUDA in place of Metal, and Ollama the same of its own preset for a Mac (last: $last)" eval '[ "$rc" = 0 ] && pide "llama.cpp: -B build -DGGML_CUDA=ON -DGGML_METAL=OFF" && pide "ollama: -S llama/server --preset darwin -DGGML_CUDA=ON -DGGML_METAL=OFF -DCMAKE_CUDA_ARCHITECTURES=native" && pide "ollama: --build build/llama-server-darwin --target llama-server --parallel 3" && pide "ollama: go build -trimpath ." && no grep -q muestra "$T/pedido" && grep -q "ollama: compilado para sm_120; su código, sin tocar" "$T/out"'
guia strata polystrata
t "Strata and PolyStrata carry one change, in one file, and it is said (last: $last)" eval '[ "$rc" = 0 ] && pide "strata: -S engine -B build -DCMAKE_BUILD_TYPE=Release -DSTRATA_ENABLE_CUDA=ON -DCMAKE_CUDA_ARCHITECTURES=native" && pide "polystrata: --build build --target strata-poly -j3" && [ "$(cat "$U/strata/engine/src/core/pinned.cu")" = "// a Mac has no linux/mman.h" ] && [ ! -e "$U/strata/app.txt" ] && [ "$(grep -c "su código, con el cambio de pinned.cu" "$T/out")" = 2 ]'
: > "$T/no-abre"; guia polystrata
t "one that does not open does not pass, though the help of PolyStrata ends in an error (last: $last)" eval '[ "$rc" != 0 ] && [ "$last" = "FIN falló polystrata-arranca" ]'
rm "$T/no-abre"; guia ultima ollama
t "the last version its author published, when asked (last: $last)" eval '[ "$rc" = 0 ] && grep -q "ollama/ollama v9.1.0$" "$T/out"'
: > "$T/ensucia"; guia ollama
t "an engine whose source the build changed does not pass (last: $last)" eval '[ "$rc" != 0 ] && [ "$last" = "FIN ollama: al compilar cambió su código" ]'
rm "$T/ensucia"; : > "$T/otro-sitio"; guia ultima ollama
t "nor one that looks for CUDA elsewhere (last: $last)" eval '[ "$rc" != 0 ] && [ "$last" = "FIN ollama no busca CUDA donde está instalada" ]'
rm "$T/otro-sitio"; : > "$T/sin-nucleos"; guia ollama
t "nor one with no code for a card (last: $last)" eval '[ "$rc" != 0 ] && [ "$last" = "FIN ollama no lleva código de tarjeta" ]'
rm "$T/sin-nucleos"; guia gpu muestra llama.cpp ollama
t "on the card: the sample, the cards llama.cpp sees, and a model in both, each in its turn and with none left behind (last: $last)" eval '[ "$rc" = 0 ] && [ "$last" = "FIN todo" ] && [ "$(grep -cx "en la tarjeta: 3" "$U/resultado/gpu-muestra.txt" "$U/resultado/gpu-muestra-make.txt" | grep -c ":1")" = 2 ] && grep -q "CUDA0" "$T/out" && grep -q "54.00 tokens" "$T/out" && [ "$(grep -c "53.00 tokens" "$T/out")" = 2 ] && grep -q -- "-m $T/modelo.gguf .*-ngl 99" "$T/llama.args" && [ ! -e "$GL" ] && no kill -0 "$(cat "$T/serve.pid")"'
mkdir "$GL"; echo "somebody else" > "$GL/owner"; guia gpu muestra
t "while somebody else has the card it is not used, and theirs stays (last: $last)" eval '[ "$rc" != 0 ] && [ -e "$GL/owner" ] && echo "$last" | grep -q "gpu-muestra"'
rm -rf "$GL"; : > "$T/xid"; guia gpu muestra llama.cpp
t "after an Xid nothing else is sent to the card (last: $last)" eval '[ "$rc" != 0 ] && echo "$last" | grep -q "^FIN .*Xid.*gpu-muestra:" && no grep -q "gpu-muestra-make\|gpu-llama" "$T/out"'
rm "$T/xid"; : > "$T/calor"; s0=$SECONDS; guia gpu llama.cpp
t "a card at 70 degrees ends what heats it, at once, and leaves the turn free (last: $last; $((SECONDS - s0)) s)" eval '[ "$rc" != 0 ] && [ "$last" = "FIN gpu-llama llegó a 75 °C" ] && [ ! -e "$GL" ] && [ $((SECONDS - s0)) -lt 40 ]'
rm "$T/calor"; echo 40 > "$T/temp"; modelo=$T/no-hay.gguf guia gpu llama.cpp
t "without a model the rest runs, and the end says how to name one (last: $last)" eval '[ "$rc" != 0 ] && [ "$last" = "FIN en la tarjeta falló: gpu-llama (sin modelo: MODELO=archivo.gguf)" ] && grep -q CUDA0 "$T/out"'
rm "$T/card"; guia gpu muestra
t "with no card, or its driver not loaded, it builds and says so (last: $last)" eval '[ "$rc" != 0 ] && echo "$last" | grep -q "^FIN compilado, pero este Mac no tiene tarjeta"'
NVG_CUDA_PREFIX=$T/empty run bash "$PG"
t "with CUDA not installed it says how to install it" eval '[ "$rc" != 0 ] && grep -q "xnvg-cuda instalar" "$T/out"'
run bash "$PG" otro
t "an engine it does not know is not built: it says what it can do" eval '[ "$rc" = 2 ] && grep -q "polystrata" "$T/out"'

# tools/toolchain.sh, the real one (setup sources it for the tools that unpack the driver and build the loader): micromamba
# notes every environment it makes in the home folder of whoever runs it (~/.conda/environments.txt) and opens a package
# folder there (~/.mamba), unless it is given another home. curl and shasum are stand-ins, and what curl leaves as
# micromamba only notes the home it was given and makes the llvm-config the script looks for
K=$T/tc; mkdir -p "$K/tools" "$K/bin" "$K/casa"; cp "$H/toolchain.sh" "$K/tools/"
cat > "$K/bin/curl" <<EOF
#!/bin/sh
while [ \$# -gt 1 ]; do [ "\$1" != -o ] || o=\$2; shift; done
cat > "\$o" <<'MM'
#!/bin/sh
echo "\$HOME" > "$T/tc.home"
while [ \$# -gt 1 ]; do [ "\$1" != -p ] || d=\$2; shift; done
mkdir -p "\$d/bin"; printf '#!/bin/sh\necho 20.1.8\n' > "\$d/bin/llvm-config"; chmod +x "\$d/bin/llvm-config"
MM
EOF
printf '#!/bin/sh\nexit 0\n' > "$K/bin/shasum"; chmod +x "$K/bin/"*
run env HOME="$K/casa" PATH="$K/bin:$PATH" bash -c ". '$K/tools/toolchain.sh'"
t "the build tools' micromamba is given a home inside vendor-local/toolchain, not the user's (it got: $(cat "$T/tc.home" 2>/dev/null))" eval '[ "$rc" = 0 ] && case $(cat "$T/tc.home") in "$(cd "$K" && pwd -P)/vendor-local/toolchain/"*) true ;; *) false ;; esac'

# the same download when the network fails. GitHub's runner lost it once with "curl: (56) Recv failure: Operation timed
# out", which curl's own --retry does not count as worth another try, and setup ended there without saying what was
# missing. The stand-in curl fails as many times as $T/tc.fail says and notes each call; sleep is a stand-in too, so
# that the pauses between tries take no time
K2=$T/tc2; mkdir -p "$K2/tools" "$K2/bin" "$K2/casa"; cp "$H/toolchain.sh" "$K2/tools/"; cp "$K/bin/shasum" "$K2/bin/"; cp "$K/bin/curl" "$K2/bin/curl.arrives"
cat > "$K2/bin/curl" <<EOF
#!/bin/sh
echo x >> "$T/tc.calls"
left=\$(cat "$T/tc.fail")
if [ "\$left" -gt 0 ]; then echo \$((left - 1)) > "$T/tc.fail"; echo "curl: (56) Recv failure: Operation timed out" >&2; exit 56; fi
exec "$K2/bin/curl.arrives" "\$@"
EOF
printf '#!/bin/sh\nexit 0\n' > "$K2/bin/sleep"; chmod +x "$K2/bin/"*
calls() { wc -l < "$T/tc.calls" | tr -d ' '; }
echo 1 > "$T/tc.fail"; : > "$T/tc.calls"
run env HOME="$K2/casa" PATH="$K2/bin:$PATH" bash -c ". '$K2/tools/toolchain.sh'"
t "a download of micromamba that loses the connection once is tried again (curl ran $(calls) times)" eval '[ "$rc" = 0 ] && [ "$(calls)" = 2 ] && [ -e "$K2/vendor-local/toolchain/env/.listo" ]'
rm -rf "$K2/vendor-local"; echo 99 > "$T/tc.fail"; : > "$T/tc.calls"
run env HOME="$K2/casa" PATH="$K2/bin:$PATH" bash -c ". '$K2/tools/toolchain.sh'"
t "and when it never arrives, it gives up after a few tries and says what it could not download (curl ran $(calls) times)" eval '[ "$rc" != 0 ] && [ "$(calls)" -ge 2 ] && [ "$(calls)" -le 6 ] && grep -q "no se pudo descargar micromamba" "$T/err" && [ ! -e "$K2/vendor-local/toolchain/env/.listo" ]'

# tools/cuda-toolkit.sh, the real one, when the download of a wheel loses the connection (they add up to gigabytes, so
# it is where a setup is most likely to meet it). Only the CUDA runtime's wheel is asked for: the other libraries are
# there already. curl fails as many times as $T/tk.fail says, shasum answers the sum the script holds for that wheel,
# and unzip leaves the library
G=$T/tk; mkdir -p "$G/bin" "$G/d"; echo x > "$G/d/libnvrtc.so.12"; echo x > "$G/d/libnvrtc-builtins.so.12.9"
suma=$(awk '/nvidia_cuda_runtime_cu12/ { getline; print $1; exit }' "$H/cuda-toolkit.sh")
cat > "$G/bin/curl" <<EOF
#!/bin/sh
echo x >> "$T/tk.calls"
left=\$(cat "$T/tk.fail")
if [ "\$left" -gt 0 ]; then echo \$((left - 1)) > "$T/tk.fail"; echo "curl: (56) Recv failure: Operation timed out" >&2; exit 56; fi
while [ \$# -gt 1 ]; do [ "\$1" != -o ] || o=\$2; shift; done
echo wheel > "\$o"
EOF
printf '#!/bin/sh\necho "%s  x"\n' "$suma" > "$G/bin/shasum"
printf '#!/bin/sh\nwhile [ $# -gt 1 ]; do [ "$1" != -d ] || d=$2; shift; done\necho lib > "$d/libcudart.so.12"\n' > "$G/bin/unzip"
printf '#!/bin/sh\nexit 0\n' > "$G/bin/sleep"; chmod +x "$G/bin/"*
tkcalls() { wc -l < "$T/tk.calls" | tr -d ' '; }
echo 1 > "$T/tk.fail"; : > "$T/tk.calls"
run env NVG_TOOLKIT_NO_CUBLAS=1 NVG_TOOLKIT_NO_EXTRAS=1 PATH="$G/bin:$PATH" bash "$H/cuda-toolkit.sh" "$G/d"
t "a wheel of the toolkit whose download loses the connection once is tried again (curl ran $(tkcalls) times)" eval '[ "$rc" = 0 ] && [ "$(tkcalls)" = 2 ] && [ -s "$G/d/libcudart.so.12" ] && grep -q "CUDA_TOOLKIT OK" "$T/out"'
rm -f "$G/d/libcudart.so.12"; echo 99 > "$T/tk.fail"; : > "$T/tk.calls"
run env NVG_TOOLKIT_NO_CUBLAS=1 NVG_TOOLKIT_NO_EXTRAS=1 PATH="$G/bin:$PATH" bash "$H/cuda-toolkit.sh" "$G/d"
t "and when it never arrives, it gives up after a few tries and names the wheel (curl ran $(tkcalls) times)" eval '[ "$rc" != 0 ] && [ "$(tkcalls)" -ge 2 ] && [ "$(tkcalls)" -le 6 ] && grep -q "no se pudo descargar nvidia_cuda_runtime_cu12" "$T/err" && [ ! -e "$G/d/libcudart.so.12" ]'

# The same script, with "sdk": which CUPTI it leaves. 13.0.85, which names the chip of the RTX 5050 (GB207) and gives
# its records there; NVIDIA's 12.9.79, the last of the CUDA 12 line, does not name it, and NVG_TOOLKIT_CUPTI=12 asks for
# that one. A tree from before the change of default holds 12.9.79 too. A tree holds one of the two,
# library and headers of the same release: the loader makes one module of it, and a program compiled with the other
# release's headers would read its records wrong. Everything else the script fetches is there already, under the names
# the script itself gives; curl notes what it is asked for, shasum answers the sum the script holds for it, and unzip
# leaves what that wheel of CUPTI has: the library, cupti.h and the cupti_version.h of its release.
C=$T/tkc; mkdir -p "$C/bin" "$C/v/620" "$C/v/cuda-sdk/include"
tr ' ' '\n' < "$H/cuda-toolkit.sh" | grep -E '^(nvidia/.*/)?lib/lib[^/]*$' | grep -v cupti | while read -r m; do echo x > "$C/v/620/${m##*/}"; done
awk 'want { if ($2 != "" && $2 !~ /cupti/) print $2; for (i = 3; i <= NF; i++) if ($i != "\\") print "lib " $i; want = 0 }
     /(^| )hdr \$P/ && /\\$/ { want = 1 }' "$H/cuda-toolkit.sh" | while read -r a b; do
  if [ "$a" = lib ]; then echo x > "$C/v/620/${b##*/}"; else mkdir -p "$C/v/cuda-sdk/include/$(dirname "$a")"; echo x > "$C/v/cuda-sdk/include/$a"; fi
done
cat > "$C/bin/curl" <<EOF
#!/bin/sh
while [ \$# -gt 1 ]; do [ "\$1" != -o ] || o=\$2; shift; done
echo "\${1##*/}" >> "$T/tkc.urls"; echo wheel > "\$o"
EOF
cat > "$C/bin/shasum" <<EOF
#!/bin/sh
awk -v u="\$(tail -1 "$T/tkc.urls")" 'index(\$0, u) { f = 1 } f { for (i = 1; i <= NF; i++) if (length(\$i) == 64 && \$i ~ /^[0-9a-f]+\$/) { print \$i "  x"; exit } }' "$H/cuda-toolkit.sh"
EOF
cat > "$C/bin/unzip" <<EOF
#!/bin/sh
case "\$(tail -1 "$T/tkc.urls")" in *cupti_cu12-12.9.79*) v=28;; *cupti-13.0.85*) v=130001;; *) echo "unzip: not a wheel of CUPTI: \$(tail -1 "$T/tkc.urls")" >&2; exit 9;; esac
all=0; libs=
while [ \$# -gt 0 ]; do case "\$1" in -d) d=\$2; shift;; 'nvidia/*') all=1;; */lib/*) libs="\$libs \${1##*/}";; esac; shift; done
for l in \$libs; do echo "CUPTI \$v" > "\$d/\$l"; done
[ \$all = 0 ] || { mkdir -p "\$d/nvidia/x/include" "\$d/nvidia/x/lib"; echo "#include <cuda.h>" > "\$d/nvidia/x/include/cupti.h"
  echo "#define CUPTI_API_VERSION \$v" > "\$d/nvidia/x/include/cupti_version.h"; }
EOF
chmod +x "$C/bin/"*
tk() { : > "$T/tkc.urls"; run env NVG_TOOLKIT_NO_CUBLAS=1 "$@" PATH="$C/bin:$PATH" bash "$H/cuda-toolkit.sh" "$C/v/620" sdk; }
cupti_is() { [ "$rc" = 0 ] && [ -s "$C/v/620/libcupti.so.$1" ] && [ ! -e "$C/v/620/libcupti.so.$2" ] && grep -q "CUPTI_API_VERSION $3\$" "$C/v/cuda-sdk/include/cupti_version.h" && [ -s "$C/v/cuda-sdk/include/cupti.h" ]; }
tk
t "a setup leaves CUPTI 13.0.85, library and headers, and fetches nothing else here ($(tr '\n' ' ' < "$T/tkc.urls"))" eval 'cupti_is 13 12 130001 && [ "$(sort -u "$T/tkc.urls")" = nvidia_cuda_cupti-13.0.85-py3-none-manylinux_2_25_x86_64.whl ]'
tk
t "and a second setup fetches nothing ($(wc -l < "$T/tkc.urls" | tr -d ' ') downloads)" eval 'cupti_is 13 12 130001 && [ ! -s "$T/tkc.urls" ]'
tk NVG_TOOLKIT_CUPTI=12
t "NVG_TOOLKIT_CUPTI=12 over that tree leaves CUPTI 12.9.79 instead, library and headers ($(tr '\n' ' ' < "$T/tkc.urls"))" eval 'cupti_is 12 13 28 && [ "$(sort -u "$T/tkc.urls")" = nvidia_cuda_cupti_cu12-12.9.79-py3-none-manylinux_2_25_x86_64.whl ]'
tk NVG_TOOLKIT_CUPTI=12
t "and a second setup with it fetches nothing ($(wc -l < "$T/tkc.urls" | tr -d ' ') downloads)" eval 'cupti_is 12 13 28 && [ ! -s "$T/tkc.urls" ]'
tk
t "a tree that holds 12.9.79 (that one, or one from before) goes to 13.0.85 with a plain setup, library and headers ($(tr '\n' ' ' < "$T/tkc.urls"))" eval 'cupti_is 13 12 130001 && [ "$(sort -u "$T/tkc.urls")" = nvidia_cuda_cupti-13.0.85-py3-none-manylinux_2_25_x86_64.whl ]'
tk NVG_TOOLKIT_CUPTI=14
t "another value stops before fetching anything and names the two it takes" eval '[ "$rc" != 0 ] && [ ! -s "$T/tkc.urls" ] && grep -q "NVG_TOOLKIT_CUPTI" "$T/err"'

# tools/cupti-prueba.sh, the real one, in a clone of its own with stand-ins for the setup and for the GPU probe: what it
# runs, in which order, and what it concludes from what the probe prints. $T/cp.case says what happens on this "card".
P=$T/cp/r; mkdir -p "$P/tools"; cp "$H/cupti-prueba.sh" "$P/tools/" 2>/dev/null
cat > "$P/tools/xnvg-cuda" <<EOF
#!/bin/sh
echo "\$NVG_TOOLKIT_CUPTI\${NVG_CUDA_REBUILD:+r}" >> "$T/cp.setups"; echo "\$NVG_TOOLKIT_CUPTI" > "$T/cp.now"
case "\$NVG_TOOLKIT_CUPTI:\$(cat "$T/cp.case")" in 13:*sin13*) echo "XNVG_CUDA FALLO: no se pudo descargar nvidia_cuda_cupti-13.0.85" >&2; exit 1;; esac
EOF
cat > "$P/tools/cuda-libs-prueba.sh" <<EOF
#!/bin/sh
o="$P/k1-results/cuda-libs2"; mkdir -p "\$o"; : > "\$o/xid.txt"; f=\$o/cupti.txt
echo "NVG_LINK op=open path=/Users/alguien/clon/build/libcupti.dylib" > "\$f"
sabe() { echo "CUPTI api \$1 (headers \$1) on NVIDIA GeForce RTX 5050, compute capability 12.0: that capability supported 1 (rc 0), this card supported \$2 (rc 0)" >> "\$f"; }
case "\$(cat "$T/cp.now"):\$(cat "$T/cp.case")" in
12:*xid12*) echo "NVRM: Xid (PCI:0000:01:00): 13" > "\$o/xid.txt";;
12:*pasa12*) sabe 28 1; echo "CUDA_LIBS cupti PASS" >> "\$f";;
12:*otra12*) sabe 28 1; echo "CUDA_LIBS cupti FAIL cuptiActivityFlushAll(1) = 2" >> "\$f";;
12:*) sabe 28 0; echo "CUDA_LIBS cupti FAIL this release of CUPTI does not support this card" >> "\$f";;
13:*pasa13*) sabe 130001 1; echo "CUDA_LIBS cupti PASS" >> "\$f";;
13:*otra13*) sabe 130001 1; echo "CUDA_LIBS cupti FAIL check: copies == 2" >> "\$f";;
13:*) sabe 130001 0; echo "CUDA_LIBS cupti FAIL this release of CUPTI does not support this card" >> "\$f";;
esac
EOF
chmod +x "$P/tools/"*
cp_run() { echo "$1" > "$T/cp.case"; : > "$T/cp.setups"; run bash "$P/tools/cupti-prueba.sh"; }
cp_setups() { tr '\n' ' ' < "$T/cp.setups"; }
cp_dice() { grep -q "$1" "$P/k1-results/cupti13/resumen.txt"; }
cp_run pasa13
t "the card run prepares CUPTI 12.9.79 with the loader built again, so that both passes run on one loader, then 13.0.85, and keeps the one that passed (setups: $(cp_setups))" eval '[ "$rc" = 0 ] && [ "$(cp_setups)" = "12r 13 " ] && cp_dice "RESULTADO: confirmado" && cp_dice "antes: .*this card supported 0" && cp_dice "despues: CUDA_LIBS cupti PASS"'
t "its summary starts with the commit of the clone the loader was built from, when git knows it" eval 'head -1 "$P/k1-results/cupti13/resumen.txt" | grep -Eq "^xnu-nvg ([0-9a-f]{7,}|sin git)$"'
t "its outputs are kept by pass, and the summary holds no path of the Mac" eval '[ -s "$P/k1-results/cupti13/antes/cupti.txt" ] && [ -s "$P/k1-results/cupti13/despues/cupti.txt" ] && no grep -q -e /Users/ -e "$T" "$P/k1-results/cupti13/resumen.txt"'
cp_run otra13
t "when 13.0.85 fails for another reason it says so and leaves the tree with 12.9.79 again (setups: $(cp_setups))" eval '[ "$(cp_setups)" = "12r 13 12 " ] && cp_dice "RESULTADO: la causa está confirmada" && cp_dice "otra razón" && no grep -q -e /Users/ -e "$T" "$P/k1-results/cupti13/resumen.txt"'
cp_run otra12,pasa13
t "when 12.9.79 says it supports the card and fails anyway, that is what the result says" eval '[ "$(cp_setups)" = "12r 13 " ] && cp_dice "RESULTADO: CUPTI 13.0.85 funciona" && no cp_dice confirmado'
cp_run otra12,otra13
t "and when both do, that the release is not the cause" eval '[ "$(cp_setups)" = "12r 13 12 " ] && cp_dice "RESULTADO: la versión de CUPTI no es la causa"'
cp_run pasa12
t "a CUPTI 12.9.79 that works is not replaced (setups: $(cp_setups))" eval '[ "$rc" = 0 ] && [ "$(cp_setups)" = "12r " ] && cp_dice "RESULTADO: CUPTI 12.9.79 funciona"'
cp_run xid12
t "an Xid stops the run there, with nothing repeated (setups: $(cp_setups))" eval '[ "$rc" != 0 ] && [ "$(cp_setups)" = "12r " ] && cp_dice Xid && no cp_dice RESULTADO'
cp_run sin13
t "a CUPTI 13.0.85 that cannot be prepared is named, and the tree goes back to 12.9.79 (setups: $(cp_setups))" eval '[ "$rc" != 0 ] && [ "$(cp_setups)" = "12r 13 12 " ] && cp_dice "no se pudo preparar el árbol con CUPTI 13" && cp_dice "nvidia_cuda_cupti-13.0.85"'

# tools/llama-comparar.sh, the real one, in a guide folder of its own: this clone next to a llama.cpp with two build
# folders. Its xnvg-cuda is a stand-in that notes what it was asked, "builds" what cmake --build names, and on the
# "card" answers as test-backend-ops and llama-completion do: the text on stdout, the rest on stderr. $T/lc.case says
# what goes wrong. A's three runs give 38, 40 and 39 tokens a second, and B's 41, 39.5 and 40.5.
Q=$T/cmp; QA=$Q/llama.cpp/build; QB=$Q/llama.cpp/build-cf; QR=$Q/comparar-build-build-cf; mkdir -p "$Q/xnu-nvg/tools" "$Q/llama.cpp"
cp "$H/llama-comparar.sh" "$Q/xnu-nvg/tools/" 2>/dev/null
# what the driver publishes: that it is ready, and the card's memory. And a model
cat > "$T/bin/ioreg" <<EOF
#!/bin/sh
case "\$*" in *NVGAccelerator*) [ -e "$T/no-vram" ] || echo '    | "PerformanceStatistics" = {"Device Utilization %"=0,"vramUsedBytes"=7495483392,"vramFreeBytes"=640811008,"Temperature(C)"=46}' ;; *) [ -e "$T/no-driver" ] || echo '    "xnvg-uvm" = "ready"' ;; esac
EOF
chmod +x "$T/bin/ioreg"; : > "$T/model.gguf"; mkdir -p "$T/home/Downloads"
cat > "$Q/xnu-nvg/tools/xnvg-cuda" <<EOF
#!/bin/sh
echo "\$*" >> "$T/lc.asked"; c=\$(cat "$T/lc.case")
case "\$1 \$2" in
"cmake -S") mkdir -p "\$5"; : > "\$5/CMakeCache.txt";;
"cmake --build") case \$c in *nocompila*) echo "/Users/alguien/llama.cpp/ggml.cu:3:1: error: no" >&2; exit 1;; esac
  mkdir -p "\$3/bin"; for p in llama-completion test-backend-ops; do : > "\$3/bin/\$p"; chmod +x "\$3/bin/\$p"; done;;
"gpu -t") d=\$(basename "\$(dirname "\$(dirname "\$4")")"); case \$(basename "\$4") in
  test-backend-ops)
    case \$c in *opsfalla*) echo "  24830/24832 tests passed"; echo "  Backend CUDA0: FAIL"; exit 1;; esac
    echo "  24832/24832 tests passed"; echo "  Backend CUDA0: OK";;
  llama-completion)
    i=\$(( \$(cat "$T/lc.n.\$d" 2>/dev/null || echo 0) + 1 )); echo \$i > "$T/lc.n.\$d"
    case \$c:\$d:\$i in *xid*:build-cf:1) exit 99;; *sinvel*:build-cf:2) echo "CUDA error: out of memory" >&2; exit 1;; esac
    texto="A GPU draws."; capas=30
    case \$c:\$d:\$i in *textoB*:build-cf:*) texto="A GPU computes.";; *norepite*:build:2) texto="A GPU is a chip.";; esac
    case \$c:\$d in *capasB*:build-cf) capas=29;; esac
    v=\$(echo "build:38.00 build:40.00 build:39.00 build-cf:41.00 build-cf:39.50 build-cf:40.50" | tr ' ' '\n' | grep "^\$d:" | sed -n "\${i}p" | cut -d: -f2)
    echo "Explain in two sentences what a GPU does. \$texto"
    { echo "load_tensors: offloaded 33/33 layers to GPU"; echo "load_tensors: offloaded \$capas/33 layers to GPU"
      echo "llama_perf_context_print: prompt eval time =     120.00 ms /    12 tokens (   10.00 ms per token,   100.00 tokens per second)"
      echo "llama_perf_context_print:        eval time =    2400.00 ms /    95 runs   (   25.00 ms per token,    \$v tokens per second)"; } >&2;;
  esac;;
esac
EOF
chmod +x "$Q/xnu-nvg/tools/xnvg-cuda"
lc_built() {  # lc_built DIR [PTX-VERSION TARGET]: a build folder; with the last two, its CUDA library holds that card code
  mkdir -p "$1/bin"; : > "$1/bin/llama-completion"; : > "$1/bin/test-backend-ops"; chmod +x "$1/bin/"*
  [ $# = 1 ] || printf '//\n// Generated by LLVM NVPTX Back-End\n//\n\n.version %s\n.target %s\n.address_size 64\n' "$2" "$3" > "$1/bin/libggml-cuda.dylib"
}
lc() {  # lc [CASE]: one comparison of build and build-cf. Leaves in $asked what the card and cmake were asked, in order
  echo "${1:-}" > "$T/lc.case"; rm -f "$T/lc.asked" "$T"/lc.n.*
  MODELO="${modelo-$T/model.gguf}" run bash "$Q/xnu-nvg/tools/llama-comparar.sh" build build-cf
  asked=$(sed -e 's/^cmake -S.*/configure/' -e 's/^cmake --build \([^ ]*\).*/build:\1/' -e 's/^gpu -t [0-9]* \([^ ]*\)\/bin\/test-backend-ops.*/ops:\1/' -e 's/^gpu -t [0-9]* \([^ ]*\)\/bin\/llama-completion.*/run:\1/' -e "s|$Q/llama.cpp/||" "$T/lc.asked" 2>/dev/null | tr '\n' ' ')
}
lc_says() { grep -q -- "$1" "$QR/resumen.txt"; }
lc_built "$QA"; lc_built "$QB"; lc
t "two builds compared on the card: B against the CPU, then the model three times with each, taking turns (asked: $asked)" eval '[ "$rc" = 0 ] && [ "$asked" = "ops:build-cf run:build run:build-cf run:build run:build-cf run:build run:build-cf " ]'
t "every run of the model asks for the same layers on the card and the guide's own prompt and settings" eval '[ "$(grep -c -- " -m $T/model.gguf -ngl 30 -v -c 2048 -n 96 --seed 1 --temp 0 -no-cnv --no-warmup -p Explain in two sentences what a GPU does.$" "$T/lc.asked")" = 6 ]'
t "its summary gives each build's speeds and their median, and the result says what B does against A" eval 'lc_says "^A: 38.00 40.00 39.00 t/s (mediana 39.00)" && lc_says "^B: 41.00 39.50 40.50 t/s (mediana 40.50)" && lc_says "^RESULTADO: B pasa test-backend-ops (24832/24832 tests passed) y genera a 40.50 t/s, frente a 39.00 de A (+3.8 %)"'
t "while it runs it says which run is on and how much of the card's memory is free" eval 'grep -q "^== modelo-B-3 (memoria libre en la tarjeta: 611 MiB)$" "$T/out"'
t "the layers are the last ones each run reports, not the first it tried, and the free memory before each run is noted" eval 'lc_says "^A: .*capas 30/33; memoria libre antes de cada corrida, en MiB: 611 611 611$" && lc_says "^B: .*capas 30/33; "'
t "and that both write the same text, each kept apart from what the program logs" eval 'lc_says "RESULTADO: .*A y B escriben el mismo texto" && [ "$(cat "$QR/modelo-B-3.txt")" = "Explain in two sentences what a GPU does. A GPU draws." ] && grep -q "eval time" "$QR/modelo-B-3.log"'
t "with nothing to read it from, it says that it does not know what card code each build holds" eval 'lc_says "^A lleva código de tarjeta: no se sabe$" && lc_says "^B lleva código de tarjeta: no se sabe$"'
t "the summary holds no path of the Mac" eval '[ -s "$QR/resumen.txt" ] && no grep -q -e /Users/ -e "$T" "$QR/resumen.txt"'
lc
t "a second comparison keeps the outputs of the first aside" eval '[ "$rc" = 0 ] && [ -s "$QR.1/resumen.txt" ] && [ ! -e "$QR.2" ]'
lc
t "and a third, those of the second, each in a folder of its own" eval '[ "$rc" = 0 ] && [ -s "$QR.2/resumen.txt" ] && [ ! -e "$QR.1/comparar-build-build-cf" ] && [ ! -e "$QR.3" ]'
: > "$T/no-vram"; lc; rm -f "$T/no-vram"
t "when the driver does not say how much memory is free, it says so and goes on" eval '[ "$rc" = 0 ] && grep -q "^== modelo-B-3 (memoria libre en la tarjeta: no se sabe)$" "$T/out" && lc_says "memoria libre antes de cada corrida, en MiB: ? ? ?$"'
lc_built "$QA" 8.5 sm_90; lc_built "$QB" 8.8 sm_120a; lc
t "the summary says what card code each build holds, which tells the clang and the architecture it was made with" eval '[ "$rc" = 0 ] && lc_says "^A lleva código de tarjeta: .target sm_90 .version 8.5$" && lc_says "^B lleva código de tarjeta: .target sm_120a .version 8.8$"'
rm -rf "$QB/bin"; : > "$QB/CMakeCache.txt"; lc
t "a B left half built is finished first, with the tree as it is now, and A is never built (asked: $asked)" eval '[ "$rc" = 0 ] && [ "$asked" = "build:build-cf ops:build-cf run:build run:build-cf run:build run:build-cf run:build run:build-cf " ] && grep -q -- "--target llama-completion test-backend-ops" "$T/lc.asked"'
rm -rf "$QB"; CMAKE_B="-DCMAKE_CUDA_ARCHITECTURES=120" lc
t "a B that is not there is configured with the guide's options and the ones named for it, and built (asked: $asked)" eval '[ "$rc" = 0 ] && echo "$asked" | grep -q "^configure build:build-cf ops:build-cf " && grep -q -- "^cmake -S $Q/llama.cpp -B $QB -DCMAKE_BUILD_TYPE=Release -DGGML_CUDA=ON -DGGML_METAL=OFF -DGGML_OPENMP=OFF -DLLAMA_BUILD_SERVER=OFF -DCMAKE_CUDA_ARCHITECTURES=120$" "$T/lc.asked"'
rm -rf "$QB/bin"; lc nocompila
t "when B does not build, nothing is sent to the card and the summary says so, without the compiler's paths (asked: $asked)" eval '[ "$rc" != 0 ] && [ "$asked" = "build:build-cf " ] && lc_says "B (build-cf) no se compiló" && no grep -q /Users/ "$QR/resumen.txt" && grep -q "error: no" "$QR/compilar-B.txt"'
lc_built "$QB"; rm -rf "$QA/bin"; lc
t "without A built it stops before anything: A is the reference and is not built here (asked: $asked)" eval '[ "$rc" != 0 ] && [ -z "$asked" ] && lc_says "A (build) no está compilada"'
lc_built "$QA"; : > "$T/no-driver"; lc
t "with the driver not loaded the card is left alone (asked: $asked)" eval '[ "$rc" != 0 ] && [ -z "$asked" ] && lc_says "driver"'
rm -f "$T/no-driver"; lc opsfalla
t "a B that fails against the CPU is still run with the model, and the result leads with the failure (asked: $asked)" eval '[ "$rc" != 0 ] && [ "$asked" = "ops:build-cf run:build run:build-cf run:build run:build-cf run:build run:build-cf " ] && lc_says "^RESULTADO: B falla en test-backend-ops (24830/24832 tests passed" && lc_says "40.50 t/s"'
lc xid
t "after an Xid nothing else is sent to the card, and there is no result (asked: $asked)" eval '[ "$rc" != 0 ] && [ "$asked" = "ops:build-cf run:build run:build-cf " ] && lc_says "Xid.*modelo-B-1" && no lc_says RESULTADO'
lc textoB
t "builds that write different texts are told apart from a build that does not repeat its own" eval '[ "$rc" = 0 ] && lc_says "RESULTADO: .*A y B escriben textos distintos (cada una repite el suyo)"'
lc norepite
t "and a build whose runs differ is named" eval '[ "$rc" = 0 ] && lc_says "RESULTADO: .*A no repite su texto de una corrida a otra" && no lc_says "B no repite"'
lc capasB
t "with different layers on the card the speeds are not given as a comparison" eval '[ "$rc" != 0 ] && lc_says "^B: .*capas 29/33" && lc_says "^RESULTADO: no vale como comparación de velocidad: .*capas" && no lc_says "frente a"'
lc sinvel
t "a run that fails or gives no speed is named, and the others still run (asked: $asked)" eval '[ "$rc" != 0 ] && [ "$asked" = "ops:build-cf run:build run:build-cf run:build run:build-cf run:build run:build-cf " ] && lc_says "^RESULTADO: no vale como comparación: .*modelo-B-2"'
modelo="$T/gone.gguf" lc
t "without the model only B against the CPU is checked, and the result says the model was not compared (asked: $asked)" eval '[ "$rc" != 0 ] && [ "$asked" = "ops:build-cf " ] && lc_says "^RESULTADO: B pasa test-backend-ops (24832/24832 tests passed); la generación no se comparó"'
t "naming the file that is missing, without its path" eval 'lc_says "no está el modelo gone.gguf$" && no grep -q -e /Users/ -e "$T" "$QR/resumen.txt"'
HOME="$T/empty" modelo= lc
t "and with no model named and none in Downloads it says how to name one (asked: $asked)" eval '[ "$rc" != 0 ] && [ "$asked" = "ops:build-cf " ] && lc_says "la generación no se comparó: no hay modelo (MODELO=ruta.gguf)$"'
# one run with each. macOS's seq counts down when the first number is the larger one (seq 2 1 gives 2 and 1), where GNU's
# gives nothing: the stand-in is the one of macOS
printf '#!/bin/sh\ni=$1\nif [ "$1" -le "$2" ]; then while [ $i -le "$2" ]; do echo $i; i=$((i + 1)); done\nelse while [ $i -ge "$2" ]; do echo $i; i=$((i - 1)); done; fi\n' > "$T/bin/seq"; chmod +x "$T/bin/seq"
RONDAS=1 lc
t "with one run of each it compares their two texts, on macOS too (asked: $asked)" eval '[ "$rc" = 0 ] && [ "$asked" = "ops:build-cf run:build run:build-cf " ] && lc_says "^RESULTADO: .*38.00 de A (+7.9 %). A y B escriben el mismo texto"'
rm -f "$T/bin/seq"
run bash "$Q/xnu-nvg/tools/llama-comparar.sh" build
t "called without its two builds it says how it is used and starts nothing" eval '[ "$rc" = 2 ] && grep -q "llama-comparar.sh A B" "$T/out"'

[ $fails = 0 ] && { echo "XNVG_CUDA_TOOL PASS $n checks"; exit 0; }
echo "XNVG_CUDA_TOOL FAIL $fails of $n"; exit 1
