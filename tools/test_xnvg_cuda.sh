#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Host test of tools/xnvg-cuda: what it runs and what it says, on a stand-in toolkit tree. Nothing is downloaded and no
# compiler or GPU is needed: cmake, the tree's compiler and its ptxas are stand-ins that record what they were asked.
set -uo pipefail
H=$(cd "$(dirname "$0")" && pwd); T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
V=$T/vendor; S=$V/cuda-sdk; mkdir -p "$S/bin" "$T/bin" "$T/empty"; : > "$S/toolchain.cmake"
printf '#!/bin/sh\nprintf "%%s\\n" "$@" > "%s/cc.argv"\n' "$T" > "$S/bin/nvg-cuda-clang++"
# NVIDIA's PTX compiler runs inside xnu-nvg's loader; when that refuses, the real ptxas ends like this
cat > "$S/bin/ptxas" <<EOF
#!/bin/sh
[ ! -e "$T/refused" ] || { echo "NVG_INPROC REFUSED the reason the loader gives" >&2; echo "ptxas: NVIDIA's PTX compiler is not available (100)" >&2; exit 1; }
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

# setup, in a stand-in checkout: the steps it runs are stand-ins that only write their name, and uname, id and xcrun
# say "an Intel Mac, not root, with Apple's tools". LLVM and CMake are already there, so nothing is downloaded.
R=$T/repo; V2=$T/v2; W2=$V2/cuda-build; D2=$V2/620.85.02; M=$T/mac
mkdir -p "$R/tools" "$R/native/cuda" "$M" "$W2/LLVM-19.1.7-macOS-X64/bin" "$W2/cmake-3.31.8-macos-universal/CMake.app/Contents/bin" "$V2/Vulkan-Headers/include"
cp "$X" "$R/tools/xnvg-cuda"
: > "$W2/LLVM-19.1.7-macOS-X64/bin/clang++"; : > "$W2/cmake-3.31.8-macos-universal/CMake.app/Contents/bin/cmake"
printf '#!/bin/sh\ncase $1 in -s) echo Darwin ;; -m) echo x86_64 ;; esac\n' > "$M/uname"
printf '#!/bin/sh\necho 501\n' > "$M/id"; printf '#!/bin/sh\nexit 0\n' > "$M/xcrun"; chmod +x "$M"/*
printf 'echo toolchain >> "%s/steps"; LLVM_CONFIG=%s/bin/llvm-config\n' "$T" "$T" > "$R/tools/toolchain.sh"
printf 'import sys\nopen("%s/steps","a").write("driver\\n")\nd=sys.argv[sys.argv.index("--dest")+1]\nimport os\nos.makedirs(d)\nopen(d+"/libcuda.so.620.85.02","w").close()\n' "$T" > "$R/prepare_driver.py"
# the toolkit step brings a library only when the test says so
printf 'echo toolkit >> "%s/steps"\n[ ! -e "%s/new-library" ] || : > "$1/libcufft.so.11"\n' "$T" "$T" > "$R/tools/cuda-toolkit.sh"
printf 'echo loader >> "%s/steps"\nmkdir -p "%s/build"\nfor f in libnvg_vulkan.dylib nvg-optional-cudart.manifest nvg-optional-nvfatbin.manifest nvg-optional-ptxjit.manifest; do : > "%s/build/$f"; done\n' "$T" "$R" "$R" > "$R/native/build_inproc.sh"
printf 'echo dylibs >> "%s/steps"\nmkdir -p "%s/cuda-sdk/bin"\ncp "%s/bin/ptxas" "%s/bin/nvg-cuda-clang++" "%s/cuda-sdk/bin/"\ncp "%s/bin/ptxas" "%s/cuda-sdk/bin/fatbinary"\n: > "%s/cuda-sdk/toolchain.cmake"\n' \
  "$T" "$V2" "$S" "$S" "$V2" "$S" "$V2" "$V2" > "$R/native/cuda/build_cuda_dylib.sh"
rm -f "$T/refused"
setup() { rm -f "$T/steps"; PATH="$M:$PATH" NVG_VENDOR_ROOT="$V2" run "$R/tools/xnvg-cuda" setup; steps=$(tr '\n' ' ' < "$T/steps" 2>/dev/null); }

setup
t "setup from nothing: the build tools, NVIDIA's driver, the toolkit, the loader and the tree, in that order (ran: $steps)" eval '[ "$rc" = 0 ] && [ "$steps" = "toolchain driver toolkit loader dylibs " ] && grep -q "SETUP OK" "$T/out"'
setup
t "setup again, with everything there: the loader is not built again (ran: $steps)" eval '[ "$rc" = 0 ] && [ "$steps" = "toolkit dylibs " ]'
: > "$T/new-library"
setup
t "setup when the toolkit step brings a library the loader was built without: the loader is built again, for its manifest (ran: $steps)" eval '[ "$rc" = 0 ] && [ "$steps" = "toolkit toolchain loader dylibs " ]'

# gpu: one command at a time on the card. Here the lock is a folder of the test, `log` (the system log) is a stand-in
# that prints what the test left in $T/xid, and the wait between two looks at the lock is the test's.
G=$T/lock; printf '#!/bin/sh\n[ ! -e "%s/no-log" ] || exit 1\ncat "%s/xid" 2>/dev/null\nexit 0\n' "$T" "$T" > "$T/bin/log"; chmod +x "$T/bin/log"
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
gpu
t "without a command it says how to use it, and takes nothing" eval '[ "$rc" != 0 ] && grep -q "gpu" "$T/err" && [ ! -e "$G" ]'

# test gpu: cmake and nvcc are stand-ins that leave, as the built example, a program that notes whether the card was
# taken when it ran.
printf '#!/bin/sh\n[ ! -d "$NVG_GPU_LOCK" ] || echo held >> "%s/held"\necho "CUDA_EXAMPLE PASS n=1"\n' "$T" > "$T/example"; chmod +x "$T/example"
cat > "$T/bin/cmake" <<EOF
#!/bin/sh
[ "\$1" != --build ] || cp "$T/example" "\$2/example"
while [ \$# -gt 1 ]; do [ "\$1" != -B ] || { mkdir -p "\$2"; echo ' --cuda-gpu-arch=sm_90 ' > "\$2/compile_commands.json"; }; shift; done
EOF
cat > "$S/bin/nvcc" <<EOF
#!/bin/sh
while [ \$# -gt 1 ]; do [ "\$1" != -o ] || cp "$T/example" "\$2"; shift; done
EOF
chmod +x "$S/bin/nvcc"
NVG_GPU_LOCK="$G" NVG_GPU_POLL=0 NVG_GPU_TRIES=2 run "$X" test gpu
t "test gpu runs the example built with cmake and the one built with nvcc, each with the card taken" eval '[ "$rc" = 0 ] && grep -q "TEST GPU PASS" "$T/out" && [ "$(grep -c held "$T/held" 2>/dev/null)" = 2 ] && [ ! -e "$G" ]'

[ $fails = 0 ] && { echo "XNVG_CUDA_TOOL PASS $n checks"; exit 0; }
echo "XNVG_CUDA_TOOL FAIL $fails of $n"; exit 1
