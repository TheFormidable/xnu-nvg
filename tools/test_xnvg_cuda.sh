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

[ $fails = 0 ] && { echo "XNVG_CUDA_TOOL PASS $n checks"; exit 0; }
echo "XNVG_CUDA_TOOL FAIL $fails of $n"; exit 1
