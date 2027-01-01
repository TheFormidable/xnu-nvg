#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# Host test of the toolkit tree's CUDA compiler driver (bin/nvg-cuda-clang++ and bin/nvcc): what it hands to clang.
# No clang, CUDA or GPU needed: clang, uname and xcrun are stand-ins that record what they were asked. Linux and macOS.
set -uo pipefail
H=$(cd "$(dirname "$0")" && pwd); T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
S=$T/cuda-sdk; SDK=$T/MacOSX.sdk; LL=$T/llvm; REAL=$T/repo/build
mkdir -p "$S/bin" "$S/lib" "$S/nvg-compat" "$REAL" "$T/bin" "$T/work/out" "$LL/bin" "$SDK/usr/include/c++/v1"
cp "$H/nvg-cuda-clang++" "$H/nvcc" "$S/bin/" 2>/dev/null; chmod +x "$S/bin/"* 2>/dev/null
: > "$REAL/libcudart.dylib"; ln -s "$REAL/libcudart.dylib" "$S/lib/libcudart.dylib"   # lib/ holds links, as in the real tree
# stand-ins
cat > "$LL/bin/clang++" <<EOF
#!/bin/sh
for a in "\$@"; do
  case \$a in
    -print-resource-dir) echo "$LL/lib/clang/\${FAKE_CLANG:-19}"; exit 0;;
    -dumpversion) echo "\${FAKE_CLANG:-19}.1.7"; exit 0;;
    --version) echo "clang version \${FAKE_CLANG:-19}.1.7 (a stand-in)"; printf '%s\n' "\$@" > "$T/argv"; exit 0;;
    --print-supported-cpus) l="20 52 70 75 80 86 87 89 90 90a"; [ "\${FAKE_CLANG:-19}" -lt 20 ] || l="100 100a 101 120 120a \$l"
      [ "\${FAKE_CLANG:-19}" -lt 23 ] || l="101 101a 103 103a 110 121 120f 88 \$l"
      echo "Some clang version \${FAKE_CLANG:-19}.1.7 (a stand-in)"; echo "Available CPUs for this target:"; for x in \$l; do printf '\tsm_%s\n' "\$x"; done; exit 0;;
  esac
done
printf '%s\n' "\$@" > "$T/argv"; { printf '%s ' "\$@"; echo; } >> "$T/runs"
[ -z "\${FAKE_FAIL:-}" ] || exit 7
# the text of a CUDA file (-E) and the files it reads (-M, -MM): each side by itself, and as clang, no -o for more than one
q=; side=; arch=; to=; cu=
for a in "\$@"; do
  case \$q\$a in -E|-M|-MM) q=; what=\$a ;; --cuda-device-only) side=card ;; --cuda-host-only) side=host ;; --cuda-gpu-arch=*) arch="\$arch \${a#*=}" ;;
    o:*) to=\$a ;; *.cu) cu=\$a ;; esac
  q=; [ "\$a" != -o ] || q=o:
done
if [ -n "\${what:-}" ] && [ -n "\$cu" ]; then
  [ -n "\$side" ] && sides=\$side || { sides="card host"; [ -z "\$to" ] || { echo "error: cannot specify -o when generating multiple output files" >&2; exit 1; }; }
  [ -z "\$to" ] || exec > "\$to"
  for x in \$sides; do
    for y in \$([ \$x = host ] && echo x || echo \$arch); do
      [ \$y != x ] || y=
      if [ "\$what" = -E ]; then echo "# 1 \"\$cu\""; echo "int \$x\$y;"; else printf 'k.o: %s with\\\\ space.h \\\\\\n  %s.h both.h\\n' "\$cu" "\$x\$y"; fi
    done
  done
  exit 0
fi
while [ \$# -gt 0 ]; do [ "\$1" != -o ] || : > "\$2"; shift; done
EOF
# what the tree's own programs were asked: the assembler, the packer, the question to the card, the one that moves the
# device image to a segment of its own
for p in ptxas fatbinary nvg-fatbin-segment; do printf '#!/bin/sh\n{ echo "%s $*"; } >> "%s/tools"\nwhile [ $# -gt 0 ]; do case $1 in -o|--create) : > "$2" ;; esac; shift; done\n' "$p" "$T" > "$S/bin/$p"; done
printf '#!/bin/sh\n[ -n "${FAKE_CARD-90}" ] || exit 1\necho "${FAKE_CARD-90}"\n' > "$S/bin/__nvcc_device_query"
chmod +x "$S/bin/"*
printf '#!/bin/sh\necho "${FAKE_OS:-Darwin}"\n' > "$T/bin/uname"
printf '#!/bin/sh\necho "%s"\n' "$SDK" > "$T/bin/xcrun"
chmod +x "$LL/bin/clang++" "$T/bin/uname" "$T/bin/xcrun"
export PATH="$T/bin:$PATH" NVG_CUDA_CLANG="$LL/bin/clang++"; unset SDKROOT NVG_CUDA_ARCH NVG_CUDA_AS_NVCC FAKE_CLANG FAKE_OS
D=$S/bin/nvg-cuda-clang++; RES=$LL/lib/clang/19; fails=0; n=0
run() { rm -f "$T/argv" "$T/runs" "$T/tools"; ( cd "$T/work" && "$@" ) > "$T/out" 2> "$T/err"; rc=$?; }   # run COMMAND...: argv, out, err, rc
has() { grep -Fxq -- "$1" "$T/argv" 2>/dev/null; }                        # one whole argument
seq_() {                                                                  # these whole arguments, one after another
  local -a a=(); local l i j; [ -e "$T/argv" ] || return 1
  while IFS= read -r l; do a[${#a[@]}]=$l; done < "$T/argv"
  for ((i = 0; i + $# <= ${#a[@]}; i++)); do
    for ((j = 0; j < $#; j++)); do [ "${a[i + j]}" = "${@:j + 1:1}" ] || continue 2; done
    return 0
  done
  return 1
}
t() { n=$((n + 1)); if "${@:2}"; then :; else fails=$((fails + 1)); echo "FAIL $1"; [ ! -s "$T/argv" ] || sed 's/^/     | /' "$T/argv"; [ ! -s "$T/err" ] || sed 's/^/     ! /' "$T/err"; fi; }
no() { ! "$@"; }

run "$D" -x cuda -c k.cu -o k.o -use_fast_math
t "nvcc's fast math flushes denormals and approximates the transcendentals, for the device only" eval 'seq_ -Xarch_device -fcuda-flush-denormals-to-zero && seq_ -Xarch_device -fcuda-approx-transcendentals'
t "and takes the approximate division and square root" eval 'seq_ -mllvm -nvptx-prec-divf32=0 && seq_ -mllvm -nvptx-prec-sqrtf32=0'
# clang's CUDA headers take libdevice's fast version of five functions when told to approximate (sin, cos, sincos, log,
# log2). NVIDIA's compiler takes six more, which libdevice has too: only the name has to change. Its fast tanh is the
# card's own instruction, said in a way LLVM understands from 22 on: for an older clang nvg_cuda_clang_fix.h writes
# the same thing under a name of its own
fast_fns() { local f; for f in expf exp10f log10f powf tanf; do seq_ -Xarch_device "-D__nv_$f=__nv_fast_$f" || return 1; done; }
t "and libdevice's fast exp, exp10, log10, pow and tan, as NVIDIA's compiler does, for the device only" fast_fns
t "and for tanh, with a clang older than 22, the one the compat header writes" eval 'seq_ -Xarch_device -D__nv_tanhf=__nvg_fast_tanhf && no has -D__nv_tanhf=__nv_fast_tanhf'
t "nvcc's fast math is not clang's, which reorders sums" no has -ffast-math
t "nvcc's spelling of fast math does not reach clang" no has -use_fast_math
FAKE_CLANG=21 run "$D" -x cuda -c k.cu -o k.o -use_fast_math
t "clang 21 is still older than that" eval 'fast_fns && seq_ -Xarch_device -D__nv_tanhf=__nvg_fast_tanhf'
FAKE_CLANG=22 run "$D" -x cuda -c k.cu -o k.o -use_fast_math
t "from clang 22 on, tanh is libdevice's fast one like the rest" eval 'fast_fns && seq_ -Xarch_device -D__nv_tanhf=__nv_fast_tanhf && no has -D__nv_tanhf=__nvg_fast_tanhf'
run "$D" k.o -o prog -use_fast_math
t "fast math is about compiling: a link line gets none of it" eval 'has k.o && no has -mllvm && no has -Xarch_device'
run "$D" -c k.cpp -o k.o -use_fast_math
t "nor does a file that is not CUDA, which nvcc hands to the host compiler as it is" eval 'has k.cpp && no has -mllvm && no has -Xarch_device'
# libdevice takes the correctly rounded square root only when told (__CUDA_PREC_SQRT), as NVIDIA's compiler tells it
# unless fast math is on. clang never says it; from 21 on it can be made to
FAKE_CLANG=23 run "$D" -x cuda -c k.cu -o k.o
t "without fast math, clang 21 and later is told to take the correctly rounded square root" seq_ -mllvm -nvvm-reflect-add=__CUDA_PREC_SQRT=1
t "without fast math every function is the exact one" eval 'has k.cu && no grep -q -e "^-D__nv_" "$T/argv"'
FAKE_CLANG=23 run "$D" -x cuda -c k.cu -o k.o -use_fast_math
t "with fast math it is not" no has -nvvm-reflect-add=__CUDA_PREC_SQRT=1
FAKE_CLANG=23 run "$D" -x cuda -c k.cu -o k.o -ffast-math
t "nor when the program asks clang itself for fast math" no has -nvvm-reflect-add=__CUDA_PREC_SQRT=1
t "clang's own fast math is clang's: the functions are not renamed for it" eval 'has -ffast-math && no grep -q -e "^-D__nv_" "$T/argv"'
FAKE_CLANG=20 run "$D" -x cuda -c k.cu -o k.o
t "an older clang does not know that option and is not given it" eval 'has k.cu && no has -nvvm-reflect-add=__CUDA_PREC_SQRT=1'
FAKE_CLANG=23 run "$D" -c k.cpp -o k.o
t "and it is about CUDA: another file is not given it" eval 'has k.cpp && no has -mllvm'
# A multiply and an add as one operation (FMA). clang's own way with CUDA (-ffp-contract=fast) writes the fused
# operation in more places than NVIDIA's compiler does: subtractions, and a product that is used again. The rule
# NVIDIA's compiler follows is in LLVM's NVPTX backend too: with contraction off in the front end and that rule asked
# for by name, clang writes what nvcc writes
fma_rule() { seq_ -Xarch_device -ffp-contract=off && seq_ -mllvm -nvptx-fma-level=1; }
fma_none() { seq_ -Xarch_device -ffp-contract=off && no has -nvptx-fma-level=1; }
run "$D" -x cuda -c k.cu -o k.o
t "a multiply and an add are joined by NVIDIA's rule, not by clang's own, on the device" fma_rule
run "$D" -x cuda -c k.cu -o k.o -use_fast_math
t "with nvcc's fast math too" fma_rule
run "$D" -x cuda -c k.cu -o k.o --fmad=true
t "--fmad=true is that rule, and its spelling does not reach clang" eval 'fma_rule && no has --fmad=true'
run "$D" -x cuda -c k.cu -o k.o --fmad=false
t "nvcc's --fmad=false: no multiply-add the source did not write, on the device" fma_none
t "and its spelling does not reach clang" no has --fmad=false
run "$D" -x cuda -c k.cu -o k.o -fmad false
t "the same with the value apart" eval 'fma_none && no has false && no has -fmad'
run "$D" -x cuda -c k.cu -o k.o --fmad=false --fmad=true
t "of two --fmad the last one counts, as with nvcc" fma_rule
run "$D" -x cuda -c k.cu -o k.o -fmad true --fmad=false
t "in the other order too" fma_none
run "$D" -x cuda -c k.cu -o k.o --fmad=false -fmad true
t "and with the value of the last one apart" eval 'fma_rule && no has true'
run "$D" -x cuda -c k.cu -o k.o -use_fast_math --fmad=false
t "--fmad=false counts with fast math as well, as with nvcc" fma_none
run "$D" -x cuda -c k.cu -o k.o --fmad=false -use_fast_math
t "whichever comes first" fma_none
run "$D" -x cuda -c k.cu -o k.o -O3 -G
t "nvcc's -G joins nothing: device code for the debugger is as written" fma_none
run "$D" -x cuda -c k.cu -o k.o -ffp-contract=fast
t "a program that tells clang itself how to contract is not told otherwise" eval 'has -ffp-contract=fast && no has -ffp-contract=off && no has -nvptx-fma-level=1'
run "$D" -x cuda -c k.cu -o k.o -ffast-math
t "nor one that asks clang itself for fast math" eval 'has -ffast-math && no has -ffp-contract=off && no has -nvptx-fma-level=1'
run "$D" -x cuda -c k.cu -o k.o -mllvm -nvptx-fma-level=2
t "nor one that names the rule: LLVM takes an option of its own only once" eval 'seq_ -mllvm -nvptx-fma-level=2 && no has -nvptx-fma-level=1 && no has -ffp-contract=off'
run "$D" -x cuda -c k.cu -o k.o -ffp-contract=fast --fmad=false
t "nvcc's own --fmad=false still counts next to it" fma_none
run "$D" k.o -o prog --fmad=false
t "and a link line gets none of it" eval 'has k.o && no has -Xarch_device && no has --fmad=false && no has -mllvm'
run "$D" -c k.cpp -o k.o
t "nor does a file that is not CUDA" eval 'has k.cpp && no has -ffp-contract=off && no has -mllvm'

run "$D" -x cuda -c k.cu -o k.o --extended-lambda -extended-lambda --expt-relaxed-constexpr -Wno-deprecated-gpu-targets
t "extended lambdas, relaxed constexpr and the deprecated-target warning need no flag" no grep -Eq 'lambda|constexpr|deprecated-gpu' "$T/argv"
t "the compile still happens" has k.cu

run "$D" -x cuda -c k.cu -o k.o -arch=sm_80
t "-arch=sm_80 names the device architecture" has --cuda-gpu-arch=sm_80
t "the architecture list nvcc defines follows it" has -D__CUDA_ARCH_LIST__=800
run "$D" -x cuda -c k.cu -o k.o --gpu-architecture sm_80
t "--gpu-architecture with its value apart" has --cuda-gpu-arch=sm_80
run "$D" -x cuda -c k.cu -o k.o -gencode arch=compute_80,code=sm_80 -gencode=arch=compute_90,code=sm_90
t "-gencode names each device architecture" eval 'has --cuda-gpu-arch=sm_80 && has --cuda-gpu-arch=sm_90'
t "and the list holds both" has -D__CUDA_ARCH_LIST__=800,900
run "$D" -x cuda -c k.cu -o k.o --gpu-architecture=sm_80 --generate-code arch=compute_86,code=sm_86 --generate-code=arch=compute_89,code=sm_89
t "the long spellings of both" has -D__CUDA_ARCH_LIST__=800,860,890
run "$D" -x cuda -c k.cu -o k.o -gencode arch=compute_80,code=sm_86 -gencode "arch=compute_80,code=[sm_89,compute_80]"
t "-gencode: the image is for what code= names, not for the PTX it would have come from; the list is in order, as nvcc's" has -D__CUDA_ARCH_LIST__=800,860,890
run "$D" -x cuda -c k.cu -o k.o -gencode arch=compute_80 -gencode arch=compute_90,code=sm_90
t "or the PTX, when there is no code=" has -D__CUDA_ARCH_LIST__=800,900
run "$D" -x cuda -c k.cu -o k.o -arch=compute_80 -code=sm_86,sm_89
t "-code the same, with -arch" has -D__CUDA_ARCH_LIST__=860,890
run "$D" -x cuda -c k.cu -o k.o --gpu-architecture compute_80 --gpu-code sm_86
t "in their long spellings" has -D__CUDA_ARCH_LIST__=860
# NVIDIA's compiler of this driver writes nothing older than sm_75 (the driver itself drives no older card)
run "$D" -x cuda -c k.cu -o k.o --cuda-gpu-arch=sm_50 --cuda-gpu-arch=sm_61 --cuda-gpu-arch=sm_70 --cuda-gpu-arch=sm_80
t "architectures of cards this driver no longer drives become the oldest it does, once" has -D__CUDA_ARCH_LIST__=750,800
t "and it says so" grep -q 'sm_50.*sm_75' "$T/err"
run "$D" -x cuda -c k.cu -o k.o -gencode arch=compute_52,code=sm_52 -Wno-deprecated-gpu-targets
t "unless told not to, as nvcc" eval 'has -D__CUDA_ARCH_LIST__=750 && [ ! -s "$T/err" ]'
t "in words CMake does not take for an option the compiler lacks" no grep -Eiq 'unrecogni|unknown|unsupported|not supported|invalid|ignor|warning: option' "$T/err"
FAKE_CLANG=23 run "$D" -x cuda -c k.cu -o k.o -arch=all-major
t "all-major: the oldest and each generation" has -D__CUDA_ARCH_LIST__=750,800,900,1000,1100,1200
FAKE_CLANG=23 run "$D" -x cuda -c k.cu -o k.o -arch=all
t "all: every architecture both compilers write" has -D__CUDA_ARCH_LIST__=750,800,860,870,880,890,900,1000,1030,1100,1200,1210
run "$D" -x cuda -c k.cu -o k.o --cuda-gpu-arch=sm_120 --cuda-gpu-arch=sm_121 --cuda-gpu-arch=sm_90 --cuda-gpu-arch=sm_90a
t "architectures that end up the same are compiled once" eval '[ "$(grep -c -- --cuda-gpu-arch= "$T/argv")" = 1 ] && has -D__CUDA_ARCH_LIST__=900'
run "$D" -x cuda -arch x86_64 -c k.cu -o k.o
t "-arch x86_64 stays the Mach-O architecture" seq_ -arch x86_64
t "with no device architecture given it is the oldest NVIDIA's compiler writes, as with nvcc: every card this driver drives runs it" eval 'has --cuda-gpu-arch=sm_75 && has -D__CUDA_ARCH_LIST__=750'
run "$D" -x cuda -c k.cu -o k.o --cuda-gpu-arch=sm_120
t "an architecture this clang cannot write becomes its newest" eval 'has --cuda-gpu-arch=sm_90 && no has --cuda-gpu-arch=sm_120 && has -D__CUDA_ARCH_LIST__=900'
t "and it says so" grep -q 'sm_120.*sm_90' "$T/err"
FAKE_CLANG=20 run "$D" -x cuda -c k.cu -o k.o --cuda-gpu-arch=sm_120
t "an architecture this clang can write is kept" eval 'has --cuda-gpu-arch=sm_120 && has -D__CUDA_ARCH_LIST__=1200 && [ ! -s "$T/err" ]'
FAKE_CLANG=20 run "$D" -x cuda -c k.cu -o k.o -arch=sm_120a
t "and so is its variant with the features only that architecture has (sm_120a)" eval 'has --cuda-gpu-arch=sm_120a && no has --cuda-gpu-arch=sm_120 && has -D__CUDA_ARCH_LIST__=1200'
run "$D" -x cuda -c k.cu -o k.o -arch=sm_120a
t "which a clang that cannot write it replaces by its newest, saying so" eval 'has --cuda-gpu-arch=sm_90 && grep -q "sm_120a.*sm_90" "$T/err"'
newer() { has --no-cuda-version-check && has --cuda-feature=+ptx90; }
FAKE_CLANG=23 run "$D" -x cuda -c k.cu -o k.o -arch=sm_110
t "an architecture NVIDIA's compiler of this driver writes and the toolkit's version does not know yet: clang is told to write it all the same, in the first PTX that has it" eval 'has --cuda-gpu-arch=sm_110 && newer && has -D__CUDA_ARCH_LIST__=1100 && [ ! -s "$T/err" ]'
FAKE_CLANG=23 run "$D" -x cuda -c k.cu -o k.o -arch=sm_120a
t "only then" eval 'has --cuda-gpu-arch=sm_120a && no newer'
FAKE_CLANG=23 run "$D" -x cuda -c k.cu -o k.o -arch=sm_88
t "sm_88, the same" eval 'has --cuda-gpu-arch=sm_88 && newer'
run "$D" -x cuda -c k.cu -o k.o -arch=sm_110
t "and not with a clang that cannot write it" eval 'has --cuda-gpu-arch=sm_90 && no newer && grep -q "sm_110.*sm_90" "$T/err"'
# CMake asks for every card CUDA 12.9 knows to find out which one the Mac has ("native"), sm_101 among them: clang writes
# it and NVIDIA's compiler in this driver does not, so the whole program CMake asks with was lost to that one
FAKE_CLANG=23 run "$D" -x cuda -c k.cu -o k.o --cuda-gpu-arch=sm_100 --cuda-gpu-arch=sm_101 --cuda-gpu-arch=sm_103
t "one that clang writes and NVIDIA's compiler does not becomes the one before it, said once" eval 'has --cuda-gpu-arch=sm_100 && has --cuda-gpu-arch=sm_103 && no has --cuda-gpu-arch=sm_101 && has -D__CUDA_ARCH_LIST__=1000,1030 && [ "$(grep -c "sm_101.*sm_100" "$T/err")" = 1 ]'
FAKE_CLANG=23 run "$D" -x cuda -c k.cu -o k.o -arch=sm_107
t "one of NVIDIA's that no clang knows becomes the one before it" eval 'has --cuda-gpu-arch=sm_103 && grep -q "sm_107.*sm_103" "$T/err"'
FAKE_CLANG=23 run "$S/bin/nvcc" -forward-unknown-to-host-compiler -t 4 $(for a in 75 80 86 87 89 90 90a 100 103 110 120 121; do printf ' --generate-code=arch=compute_%s,code=[compute_%s]' $a $a; done) -x cu -c k.cu -o k.o
t "the list Ollama compiles for when none is named" eval '[ $rc = 0 ] && has -D__CUDA_ARCH_LIST__=750,800,860,870,890,900,1000,1030,1100,1200,1210 && [ "$(grep -c -- --cuda-gpu-arch= "$T/argv")" = 11 ] && [ ! -s "$T/err" ]'
run "$D" -x cuda -c k.cu -o k.o
t "clang's first CUDA pipeline, not the new offloading driver: that one links device code with nvlink, which does not exist here, and leaves the PTX out" has --no-offload-new-driver
run "$D" -x cuda -c k.cu -o k.o --cuda-gpu-arch=sm_90 --no-cuda-include-ptx=sm_90
t "CMake's NN-real does not take the PTX out: a card newer than what clang writes runs only that" eval 'has --cuda-gpu-arch=sm_90 && no grep -q -- no-cuda-include-ptx "$T/argv"'
NVG_CUDA_ARCH=sm_80 run "$D" -x cuda -c k.cu -o k.o
t "NVG_CUDA_ARCH is the architecture when none is given" eval 'has --cuda-gpu-arch=sm_80 && no has --cuda-gpu-arch=sm_75'

run "$D" -x cuda -c k.cu -o k.o -Xcompiler=-fPIC,-Wall -Xcompiler -Wextra --std c++17 -ccbin /usr/bin/g++
t "-Xcompiler options go to the compiler" eval 'has -fPIC && has -Wall && has -Wextra && no has -Xcompiler'
t "--std with its value apart" has -std=c++17
t "the host compiler nvcc would use is not asked for" no grep -q 'g++\|ccbin' "$T/argv"
run "$D" -x cu -c k.cu -o k.o
t "nvcc's language name" seq_ -x cuda

run "$D" -x cuda -c k.cu -o k.o; cp "$T/argv" "$T/plain"
run "$D" -x cuda -c k.cu -o k.o -lineinfo --generate-line-info -compress-mode=size --compress-mode=balance --diag-suppress=20012 -diag-suppress 177 \
  --threads 4 --threads=2 -rdc=false --relocatable-device-code=false -expt-extended-lambda --expt-extended-lambda -expt-relaxed-constexpr \
  --Wno-deprecated-gpu-targets -ccbin=/usr/bin/g++ --compiler-bindir /usr/bin/g++ --compiler-bindir=/usr/bin/g++
t "nvcc's options about its own messages, host compiler, threads and image change nothing" cmp -s "$T/argv" "$T/plain"
# Every option of nvcc 12.9 (nvcc --help) that is about its own work: its phases, its host compiler, its threads, its
# messages, its image. Each spelling, with its value joined and apart: nothing reaches clang, and the value is not
# taken for a file
same() { cmp -s "$T/argv" "$T/plain" || { echo "     (given: $o)"; return 1; }; }
for o in --allow-unsupported-compiler -objtemp --objdir-as-tempdir -use-local-env --force-cl-env-setup -noprof --dont-use-profile -nodlink \
    --no-device-link -nohdinitlist --no-host-device-initializer-list -nohdmoveforward --no-align-double -src-in-ptx --source-in-ptx --restrict \
    -extra-device-vectorization -keep-device-functions -ewp --extensible-whole-program -no-compress --no-compress -astoolspatch -reloc-ptx \
    -err-no --display-error-number -no-err-no -aug-hls -forward-unknown-to-host-compiler --forward-unknown-to-host-linker -forward-unknown-opts \
    -dlto --dlink-time-opt -lto -gen-opt-lto -Wdefault-stream-launch --Wmissing-launch-bounds -Wext-lambda-captures-this -link --link -dw --device-w; do
  run "$D" -x cuda -c k.cu -o k.o $o
  t "nvcc's $o changes nothing for clang" same
done
for o in threads split-compile split-compile-extended arbin archiver-binary cudadevrt ldir libdevice-directory target-dir target-directory \
    Xnvlink nvlink-options Xarchive archive-options Xcudafe Xcicc static-global-template-stub device-entity-has-hidden-visibility Ofc Ofast-compile dopt \
    opt-info optimization-info diag-error diag-suppress diag-warn hls host-linker-script brief-diag brief-diagnostics jtd jump-table-density \
    device-stack-protector qpp-config compress-mode time run-args idp input-drive-prefix ddp dp drive-prefix fdevice-time-trace \
    keep-dir ccbin compiler-bindir relocatable-device-code=false rdc=false; do
  case $o in *=*) forms="-$o --$o" ;; *) forms="-$o=v.cu --$o=v.cu -$o#v.cu --$o#v.cu" ;; esac
  for o in $forms; do run "$D" -x cuda -c k.cu -o k.o ${o/\#/ }; t "nvcc's $o changes nothing for clang, and its value is not a file" same; done
done
for o in "-rdc false" "--relocatable-device-code false" "-t 4" "-t4" "-t=4" "-e k" "--entries=k,j"; do
  NVG_CUDA_AS_NVCC=1 run "$D" -x cuda -c k.cu -o k.o $o; t "nvcc's $o changes nothing for clang" same
done
run "$D" -x cuda -c k.cu -o k.o -maxrregcount=32 --maxrregcount 24
t "-maxrregcount is the assembler's" eval 'seq_ -Xcuda-ptxas --maxrregcount=32 && seq_ -Xcuda-ptxas --maxrregcount=24'
run "$D" -x cuda -c k.cu -o k.o -Xptxas -v,--opt-level=2 --ptxas-options=-w
t "-Xptxas options go to the assembler" eval 'seq_ -Xcuda-ptxas -v && seq_ -Xcuda-ptxas --opt-level=2 && seq_ -Xcuda-ptxas -w && no has -Xptxas'
run "$D" -x cuda -c k.cu -o k.o -res-usage
t "-res-usage asks the assembler for its report" seq_ -Xcuda-ptxas --verbose
run "$D" -x cuda -c k.cu -o k.o -default-stream=per-thread
t "-default-stream=per-thread: the toolkit's macro and clang's launches" eval 'has -DCUDA_API_PER_THREAD_DEFAULT_STREAM=1 && seq_ -Xclang -fgpu-default-stream=per-thread'
run "$D" -x cuda -c k.cu -o k.o -DCUDA_API_PER_THREAD_DEFAULT_STREAM
t "and the macro alone, which nvcc takes for the same" seq_ -Xclang -fgpu-default-stream=per-thread
run "$D" -c k.cpp -o k.o -DCUDA_API_PER_THREAD_DEFAULT_STREAM
t "and a file that is not CUDA keeps the macro alone" eval 'has -DCUDA_API_PER_THREAD_DEFAULT_STREAM && no has -fgpu-default-stream=per-thread'
run "$D" -x cuda -c k.cu -o k.o --default-stream legacy
t "--default-stream legacy is how it already is" same
FAKE_CLANG=23 run "$D" -x cuda -c k.cu -o k.o; cp "$T/argv" "$T/plain23"
FAKE_CLANG=23 run "$D" -x cuda -c k.cu -o k.o -ftz=true
t "-ftz=true flushes denormals, on the device, and nothing else" eval 'seq_ -Xarch_device -fcuda-flush-denormals-to-zero && no has -nvptx-prec-divf32=0 && seq_ -mllvm -nvvm-reflect-add=__CUDA_PREC_SQRT=1'
FAKE_CLANG=23 run "$D" -x cuda -c k.cu -o k.o --prec-div false
t "--prec-div false: the fast division alone" eval 'seq_ -mllvm -nvptx-prec-divf32=1 && no has -fcuda-flush-denormals-to-zero && seq_ -mllvm -nvvm-reflect-add=__CUDA_PREC_SQRT=1'
FAKE_CLANG=23 run "$D" -x cuda -c k.cu -o k.o -prec-sqrt=false
t "-prec-sqrt=false: the fast square root alone" eval 'seq_ -mllvm -nvptx-prec-sqrtf32=0 && no has -nvvm-reflect-add=__CUDA_PREC_SQRT=1 && no has -nvptx-prec-divf32=1'
FAKE_CLANG=23 run "$D" -x cuda -c k.cu -o k.o -ftz=false --prec-div=true -prec-sqrt true
t "and with their other value, as without them" cmp -s "$T/argv" "$T/plain23"
run "$D" -x cuda -c k.cu -o k.o -use_fast_math -ftz=false -prec-div=true -prec-sqrt=true
t "next to -use_fast_math each keeps what it says" eval 'no has -fcuda-flush-denormals-to-zero && no grep -q "nvptx-prec-divf32\|nvptx-prec-sqrtf32" "$T/argv" && seq_ -Xarch_device -fcuda-approx-transcendentals'
run "$D" -x cuda --compile k.cu --output-file=k.o --include-path=/a,/b --define-macro X=1,Y --undefine-macro=Z --system-include /s --pre-include p.h --optimize 3 -m 64
t "the long spellings of the options every compiler has" eval 'has -c && seq_ -o k.o && has -I/a && has -I/b && has -DX=1 && has -DY && has -UZ && seq_ -isystem /s && seq_ -include p.h && has -O3 && has -m64 && no grep -q -- "^--\(comp\|out\|incl\|def\|undef\|sys\|pre\|opt\)" "$T/argv"'
run "$D" k.o --library-path=/l1,/l2 --library cublas,cufft --output-file prog
t "and of the linker's" eval 'has -L/l1 && has -L/l2 && has -lcublas && has -lcufft && seq_ -o prog'
run "$D" -x cuda -c k.cu -o k.o -O 2 -std c++20 --machine=64 --no-exceptions -ftemplate-depth 512 --ftemplate-backtrace-limit=0 --disable-warnings -frandom-seed x
t "values apart where clang wants them joined" eval 'has -O2 && has -std=c++20 && has -m64 && has -fno-exceptions && has -ftemplate-depth=512 && has -ftemplate-backtrace-limit=0 && has -w && has -frandom-seed=x'
run "$D" -x cuda k.cu -o k.o --dryrun -c
t "--dryrun shows the steps and runs none" has -###
run "$D" -x cuda -c k.cu -o k.o --keep --keep-dir /tmp/x
t "--keep leaves the intermediate files, where clang does" eval 'has -save-temps && no grep -q "keep\|/tmp/x" "$T/argv"'
run "$D" -x cuda -fdevice-syntax-only k.cu
t "-fdevice-syntax-only looks at the device code and links nothing" eval 'has -fsyntax-only && has --cuda-device-only && no grep -q -- "^-L" "$T/argv"'
printf '%s\n' '-DFROM_FILE="a b" -I/of' "'-DQ=c d'" > "$T/opts"
run "$D" -x cuda -c k.cu -o k.o -optf "$T/opts"
t "-optf: the options in a file, with their quotes" eval 'has "-DFROM_FILE=a b" && has -I/of && has "-DQ=c d" && no has "$T/opts"'
run "$D" -x cuda -c k.cu -o k.o --options-file="$T/opts" -DLAST
t "and what follows is still read" eval 'has -I/of && has -DLAST'
for f in -cuda -ltoir -optix-ir --optix-ir -run; do
  NVG_CUDA_AS_NVCC=1 run "$D" $f k.cu
  t "$f, which clang cannot do, is refused by name and nothing is compiled" eval '[ "$rc" = 2 ] && grep -q -- "$f" "$T/err" && [ ! -e "$T/argv" ]'
done

# what nvcc makes with the device code alone
NV() { NVG_CUDA_AS_NVCC=1 run "$D" "$@"; }
NV -ptx -arch=sm_80 dir/k.cu
t "-ptx writes k.ptx here, for one architecture, and links nothing" eval 'has --cuda-device-only && has -S && seq_ -o k.ptx && has --cuda-gpu-arch=sm_80 && no grep -q -- "^-L\|^-l" "$T/argv"'
NV --ptx k.cu --output-file out.ptx
t "or where it is told" eval 'seq_ -o out.ptx && has --cuda-gpu-arch=sm_75'
NV -cubin -arch=sm_90 k.cu
t "-cubin writes k.cubin" eval 'has --cuda-device-only && has -c && seq_ -o k.cubin'
NV -cubin -arch=sm_80 -code=sm_80,sm_90 k.cu
t "-ptx and -cubin are for one architecture, as with nvcc" eval '[ "$rc" = 2 ] && [ ! -e "$T/argv" ]'
NV -cubin -arch=sm_90 k.ptx -o a.cubin
t "-cubin of PTX is the assembler's work" eval '[ "$rc" = 0 ] && [ ! -e "$T/argv" ] && grep -Fxq "ptxas -m64 --gpu-name=sm_90 -o a.cubin k.ptx" "$T/tools"'
NV -fatbin -gencode arch=compute_80,code=sm_80 -gencode arch=compute_90,code=sm_90 k.cu
t "-fatbin packs the PTX and the code of each architecture in k.fatbin" eval '[ "$(grep -c -- "--cuda-device-only" "$T/runs")" = 4 ] && [ "$(grep -c "^fatbinary .*--create k.fatbin .*kind=ptx,sm=80.*kind=elf,sm=80.*kind=ptx,sm=90.*kind=elf,sm=90" "$T/tools")" = 1 ]'
NV -c -odir objs k.cu
t "-odir is where the object goes" seq_ -o objs/k.o
printf '#!/bin/sh\necho "ar $*" >> "%s/tools"\n' "$T" > "$T/bin/ar"; chmod +x "$T/bin/ar"
NV -lib k.cu j.cpp z.o -o libk.a
t "-lib compiles what needs it and makes a library of all" eval '[ "$(grep -c -- "-c [kj]\.c" "$T/runs")" = 2 ] && grep -q "^ar rcs libk.a .*k.o .*j.o z.o$" "$T/tools"'
FAKE_FAIL=1 NV -lib k.cu -o libk.a
t "and not when a file does not compile" eval '[ "$rc" != 0 ] && no grep -qs "^ar" "$T/tools"'
rm -f "$T/bin/ar"

# plain C and C++ in the command of a .cu, a whole program in one line: nvcc gives each of them to the host compiler by
# itself. What clang is told to compile CUDA goes for every file of its command, and on macOS a plain .cpp does not compile
# with it: clang's CUDA headers are in front of the C++ library's
of() { grep -F -- " $1 " "$T/runs" 2>/dev/null; }     # of FILE: the run of clang it was in
NV -O2 -DM=1 a.cpp k.cu lib/b.c z.o -lm -L/l -o prog
t "a .cpp next to a .cu is compiled by itself, with the options of the command and nothing of CUDA's" eval '[ "$(grep -c . "$T/runs")" = 3 ] && of a.cpp | grep -q -- "-O2 -DM=1 " && of a.cpp | grep -q -- " -c .*a.cpp" && no eval "of a.cpp | grep -q \"cuda_wrappers\|clang_fix\|cuda-gpu-arch\| k\.cu \| z\.o \""'
t "a .c the same way, and as C" eval 'of lib/b.c | grep -q -- "-x c lib/b.c " && no eval "of lib/b.c | grep -q cuda-gpu-arch"'
t "with the list of architectures, which nvcc tells them too" eval 'of a.cpp | grep -q -- "-D__CUDA_ARCH_LIST__=750 " && of lib/b.c | grep -q -- "-D__CUDA_ARCH_LIST__=750 "'
t "and without a word about the libraries, which are for the link" eval 'of a.cpp | grep -q -- "-Wno-unused-command-line-argument"'
A=$(grep "a\.o$" "$T/argv"); B=$(grep "b\.o$" "$T/argv")
t "then the .cu is compiled and all is linked, with each object in its file's place" eval '[ -n "$A" ] && [ -n "$B" ] && seq_ "$A" k.cu -x none "$B" -x none z.o -lm && seq_ -o prog && has --cuda-gpu-arch=sm_75 && no has a.cpp && no has lib/b.c'
t "and those objects are not left behind" eval '[ -n "$A" ] && [ ! -e "$A" ] && [ ! -e "${A%/*}" ]'
NV k.cu -x cu a.cpp -o prog
t "a .cpp that is said to be CUDA goes with the .cu" eval '[ "$(grep -c . "$T/runs")" = 1 ] && has a.cpp'
NV a.cpp b.cpp k.o -o prog
t "and with no CUDA to compile, one command does all" eval '[ "$(grep -c . "$T/runs")" = 1 ] && seq_ a.cpp b.cpp k.o'
NV -c a.cpp k.cu lib/b.c
t "-c of all of them leaves the object of each one here" eval '[ "$(grep -c . "$T/runs")" = 3 ] && of a.cpp | grep -q -- "-o a.o " && of k.cu | grep -q -- "-o k.o " && of lib/b.c | grep -q -- "-o b.o " && no eval "of a.cpp | grep -q cuda-gpu-arch"'
NV --cuda-gpu-arch=sm_No CUDA devices found. -c k.cu -o k.o
t "what CMake makes of native with no card is said for what it is" eval '[ "$rc" = 2 ] && grep -q "native.*no card.*CMAKE_CUDA_ARCHITECTURES=120" "$T/err" && [ ! -s "$T/runs" ]'
NV -arch sm_90 -c a.cpp
t "a plain file alone knows the architectures too, as nvcc's" eval 'has -D__CUDA_ARCH_LIST__=900 && no has --cuda-gpu-arch=sm_90'
NV -arch sm_35 -c a.cpp
t "and not a word is said about them: no device code is made" eval '[ "$rc" = 0 ] && [ ! -s "$T/err" ] && has -D__CUDA_ARCH_LIST__=750'
FAKE_CLANG=23 NV -arch sm_110 -c a.cpp
t "nor is anything of the device's compiler asked for" eval 'has -D__CUDA_ARCH_LIST__=1100 && no has --no-cuda-version-check'
# one text for a CUDA file, as nvcc gives: what the card's compiler reads for the first architecture. A cache (ccache) keeps
# objects by it, and finds in it the files they come from: the rest goes behind it, where no compiler looks
NV -gencode arch=compute_80,code=sm_80 -gencode arch=compute_90,code=sm_90 -E k.cu -o k.ii
t "-E of a CUDA file is one text, in the file -o names" eval '[ "$rc" = 0 ] && [ "$(grep -v "^#" "$T/work/k.ii" | head -1)" = "int cardsm_80;" ] && [ "$(${CXX:-c++} -E -P -x c++ "$T/work/k.ii" | grep .)" = "int cardsm_80;" ]'
t "with what the other architectures and the host read behind it" eval 'grep -q "^int cardsm_90;" "$T/work/k.ii" && grep -q "^int host;" "$T/work/k.ii" && [ "$(grep -c "^# 1 \"k.cu\"" "$T/work/k.ii")" = 3 ]'
cp "$T/work/k.ii" "$T/one"; NV -gencode arch=compute_80,code=sm_80 -gencode arch=compute_90,code=sm_90 -E k.cu
t "and the same without -o" cmp -s "$T/out" "$T/one"
run "$D" -x cuda --cuda-gpu-arch=sm_120 -E -o k.ii k.cu
t "and for what calls it by clang's name" eval '[ "$rc" = 0 ] && [ "$(${CXX:-c++} -E -P -x c++ "$T/work/k.ii" | grep .)" = "int cardsm_90;" ]'
run "$D" -x cuda --cuda-host-only -E k.cu -o k.ii
t "who asks clang for one side gets that one" eval '[ "$rc" = 0 ] && [ "$(grep -c . "$T/runs")" = 1 ] && [ "$(cat "$T/work/k.ii")" = "$(printf "# 1 \"k.cu\"\nint host;")" ]'
deps() { printf '%s : %s \\\n    with\\ space.h \\\n    cardsm_75.h \\\n    both.h \\\n    host.h\n\n' "$1" k.cu; }
NV -MM k.cu -o k.d
t "the files a CUDA file reads are those of the card's code and the host's, a line each, as nvcc writes them and find_package(CUDA) reads them" eval '[ "$rc" = 0 ] && deps k.o | cmp -s - "$T/work/k.d"'
NV -M k.cu; t "and the same without -o" eval 'deps k.o | cmp -s - "$T/out"'
NV -M -MF k2.d k.cu; t "or in the file -MF names" eval 'deps k.o | cmp -s - "$T/work/k2.d" && [ ! -s "$T/out" ]'
NV -E -MD -MF k3.d k.cu; t "-MF next to -E is the list that -MD writes, not where the text goes (sccache asks so)" eval 'grep -q "^int host;" "$T/out" && seq_ -MF k3.d && [ ! -e "$T/work/k3.d" ]'
FAKE_FAIL=1 NV -E k.cu -o no.ii; t "one that cannot be read stops with the compiler's code" eval '[ "$rc" = 7 ] && [ "$(grep -c . "$T/runs")" = 1 ]'
NV -E k.cu k2.cu; t "two files: each one by itself" eval '[ "$rc" = 0 ] && [ "$(grep -c "^int cardsm_75;" "$T/out")" = 2 ] && [ "$(grep -c "^#endif" "$T/out")" = 2 ]'
NV -M a.cpp k.cu
t "-M (and -E) of all of them reads each one its way" eval 'of k.cu | grep -q -- "cuda-gpu-arch" && no eval "of a.cpp | grep -q \"cuda-gpu-arch\|clang_fix\""'
FAKE_FAIL=1 NV a.cpp k.cu -o prog2
t "one that does not compile stops it there, with the compiler's code" eval '[ "$rc" = 7 ] && [ "$(grep -c . "$T/runs")" = 1 ] && [ ! -e "$T/work/prog2" ]'

run "$D" -x cuda -c k.cu -o k.o -Werror all-warnings
t "nvcc's -Werror names a kind of warning, clang's does not" eval 'has -Werror && no has all-warnings'
run "$D" -x cuda -c k.cu -o k.o -Werror -O2
t "clang's own -Werror takes nothing with it" eval 'has -Werror && has -O2'
run "$D" -x cuda -c k.cu -o k.o -Werror cross-execution-space-call,reorder
t "and one kind of warning is not all of them" eval 'has -Werror=reorder && no has -Werror && no grep -q cross "$T/argv"'
run "$D" -x cuda -c k.cu -o k.o -Xcompiler "-Wall -Wextra" --compiler-options=-fPIC
t "-Xcompiler options joined in one argument, as CMake projects pass them" eval 'has -Wall && has -Wextra && has -fPIC'
run "$D" k.o -o prog -Xlinker -rpath,/x --linker-options=-dead_strip
t "-Xlinker options go to the linker" eval 'has -Wl,-rpath,/x && has -Wl,-dead_strip && no has -Xlinker'
# what NVIDIA's nvcc 12.9 does with the value of these options, seen with its -dryrun: it parts it at the commas that are not
# between "", takes \x for x, and hands the rest to a shell. CMake's find_package(CUDA) counts on it: ,"-fPIC","-g"
run "$D" -x cuda -c k.cu -o k.o -Xcompiler ',"-fPIC","-DA=b c"' -Xcompiler '-DQ=\\\"z\\\"' -Xcompiler '"-DC=x,y",-g' --compiler-options "'-DS=1 2' -Wall" -Xptxas ',"-v","--opt-level=2"'
t "what is in quotes, as find_package(CUDA) writes it" eval 'has -fPIC && has "-DA=b c" && has "-DQ=\"z\"" && has "-DC=x,y" && has -g && has "-DS=1 2" && has -Wall && seq_ -Xcuda-ptxas -v && seq_ -Xcuda-ptxas --opt-level=2 && no has ""'
run "$D" k.o -o prog -Xlinker ',"-rpath","/a b"'; t "and for the linker" has "-Wl,-rpath,/a b"
run "$D" -x cuda -c k.cu -o k.o -G
t "-G is debug information for the device code" eval 'has -g && has --cuda-noopt-device-debug && no has -G'
t "and leaves that code as it is written" no seq_ -Xarch_device -O3
for o in "" -O0 -O2 -g; do
  run "$D" -x cuda -c k.cu -o k.o $o
  t "without it the device code is optimized, ${o:-with no -O}: the level of the command is the host's, as with nvcc" eval 'seq_ -Xarch_device -O3 && { [ -z "$o" ] || has "$o"; }'
done
run "$D" -x cuda -c k.cu -o k.o -Xarch_device -O1
t "what clang was told about the device code stays" eval 'seq_ -Xarch_device -O1 && no seq_ -Xarch_device -O3'
run "$D" -x cuda -c k.cu -o k.o -arch=native
t "-arch=native is what the card says it is" eval 'has --cuda-gpu-arch=sm_90 && no grep -q native "$T/argv"'
FAKE_CLANG=23 FAKE_CARD=120 run "$D" -x cuda -c k.cu -o k.o -arch=native
t "whatever it is" eval 'has --cuda-gpu-arch=sm_120 && [ ! -s "$T/err" ]'
FAKE_CARD= run "$D" -x cuda -c k.cu -o k.o -arch=native
t "and with no card that answers, the default one, saying so, as nvcc" eval '[ "$rc" = 0 ] && has --cuda-gpu-arch=sm_75 && grep -q "native" "$T/err"'
run "$D" -x cuda -c k.cu -o k.o -gencode "arch=compute_80,code=[sm_80,compute_80]"
t "-gencode with a list of code targets" eval 'has --cuda-gpu-arch=sm_80 && has -D__CUDA_ARCH_LIST__=800'
run "$D" .c -Xcompiler --version
t "the host compiler's version, as llama.cpp asks nvcc for it, is clang's" has --version

for f in -rdc=true --relocatable-device-code=true -dc --device-c -dlink --device-link; do
  run "$D" -x cuda -c k.cu -o k.o $f
  t "$f (relocatable device code) is refused by name, and nothing is compiled" eval '[ "$rc" = 2 ] && grep -q -- "$f" "$T/err" && [ ! -e "$T/argv" ]'
done

run "$D" -x cuda -c "$T/a b/k.cu" -o k.o "-DNAME=two words" -I"$T/a b/inc"
t "arguments with spaces arrive whole" eval 'has "$T/a b/k.cu" && has "-DNAME=two words" && has "-I$T/a b/inc"'

run "$D" -x cuda -c k.cu -o k.o
t "macOS: this tree is the CUDA installation" has "--cuda-path=$S"
t "macOS: the SDK's libc++, behind our math.h and clang's CUDA wrappers" seq_ -nostdinc++ -isystem "$S/nvg-compat" -isystem "$RES/include/cuda_wrappers" -isystem "$SDK/usr/include/c++/v1"
t "macOS: the SDK" seq_ -isysroot "$SDK"
t "macOS: CUDA's version, not the SDK's, picks the launch ABI" seq_ -Xclang -target-sdk-version=12.5
t "macOS: the clang < 21 fix is included" seq_ -include "$S/nvg-compat/nvg_cuda_clang_fix.h"
t "macOS: and the macros that go before clang's own CUDA header" seq_ -imacros "$S/nvg-compat/nvg_cuda_before.h"
t "macOS: libc++ is allowed and the toolkit's version is not warned about" eval 'has -D_ALLOW_UNSUPPORTED_LIBCPP && has -Wno-unknown-cuda-version'
t "a loop the optimizer could not unroll is not a warning, as with nvcc (it would be an error with -Werror)" has -Wno-pass-failed
t "a function of the processor is not judged when compiling for the card, as with nvcc" has -fgpu-defer-diag
t "compiling adds nothing for the linker" no grep -q -- '-Wl,\|^-L' "$T/argv"

run "$D" -x cuda -c k.cu -o k.o "--cuda-path=/elsewhere" -isysroot /my/sdk -D__CUDA_ARCH_LIST__=700
t "what the caller already chose is not chosen again" eval 'no has "--cuda-path=$S" && no has "$SDK" && no has -D__CUDA_ARCH_LIST__=900'

run "$D" -x cuda -c k.cu -o k.o -nostdinc++ -isystem /my/libcxx
t "nor a C++ library, when the caller brings its own" no has "$SDK/usr/include/c++/v1"
SDKROOT=/env/sdk run "$D" -x cuda -c k.cu -o k.o
t "macOS: SDKROOT names the SDK" seq_ -isysroot /env/sdk
for f in -S -E -fsyntax-only -M -MM; do
  run "$D" -x cuda $f k.cu
  t "$f produces nothing to link, so nothing is added for the linker" no grep -q -- '-Wl,\|^-L' "$T/argv"
done

# clang puts the device image next to the pointer to it, and Apple's ld crashes when the image passes 256 MB: once the
# object is written the image goes to a segment of its own, so that any compiler can link it
moved() { cat "$T/tools" 2>/dev/null; }
run "$D" -x cuda -c k.cu -o out/k.o
t "macOS: the device image of an object goes to a segment of its own" [ "$(moved)" = "nvg-fatbin-segment out/k.o" ]
run "$D" -c dir/k.cu
t "with the name the object gets when none is given" [ "$(moved)" = "nvg-fatbin-segment k.o" ]
FAKE_FAIL=1 run "$D" -x cuda -c k.cu -o k.o
t "a compile that fails says so and goes no further" eval '[ "$rc" = 7 ] && [ -z "$(moved)" ]'
for o in "-c main.cpp" "-x cuda -S k.cu" "-x cuda -c k.cu -###" "-x cuda -c k.cu --cuda-device-only" "-x cuda -c k.cu --cuda-host-only" "k.o -o prog"; do
  run "$D" $o; t "nothing else is touched ($o)" [ -z "$(moved)" ]
done
FAKE_OS=Linux run "$D" -x cuda -c k.cu -o k.o
t "nor on Linux" [ -z "$(moved)" ]

run "$D" -c main.cpp -o main.o
t "a C++ file is compiled without CUDA options" no grep -q 'cuda\|offload' "$T/argv"
t "macOS: but with the SDK and its libc++" eval 'seq_ -isysroot "$SDK" && seq_ -nostdinc++ -isystem "$SDK/usr/include/c++/v1"'

run "$D" k.o main.o -o prog -lcublas
t "linking: the tree's libraries" has "-L$S/lib"
t "linking: the directory the libraries are really in is the rpath" has "-Wl,-rpath,$REAL"
t "linking, macOS: the device image in a segment of its own, and the SDK" eval 'has -Wl,-rename_section,__NV_CUDA,__nv_fatbin,__NV_FATBIN,__nv_fatbin && no has -Wl,-no_fixup_chains && seq_ -isysroot "$SDK"'
t "linking adds nothing for the compiler" no grep -q 'cuda-path\|nostdinc\|-include\|offload' "$T/argv"
# CMake 4 and later, with clang 20 and later, ask for the device link of the new offloading driver on every CUDA link
# line; there is none to do here (each object already carries its device code) and nothing that could do it
run "$D" --offload-link k.o main.o -o prog -lcublas
t "linking: the new driver's device link CMake 4 asks for is left out, and the link goes on" eval 'no grep -q offload "$T/argv" && has k.o && has -lcublas && has "-L$S/lib"'
run "$D" -shared --offload-link -Wl,-install_name,@rpath/libk.dylib -o libk.dylib k.o
t "linking a library: the same" eval 'no grep -q offload "$T/argv" && has -shared && has k.o'
run "$D" k.o -o prog "-Wl,-rpath,$REAL"
t "linking: an rpath already there is not repeated" [ "$(grep -Fxc -- "-Wl,-rpath,$REAL" "$T/argv")" = 1 ]
run "$D" k.o -o prog
t "linking as clang: the runtime is the build system's to name" no has -lcudart
# a library with no name of its own is recorded by the path it was written to in whatever links it: CMake gives CUDA
# libraries none on macOS
run "$D" -shared k.o -o out/libk.1.dylib
t "linking a library, macOS: its name, if none was given, is the one a program finds it by" has -Wl,-install_name,@rpath/libk.1.dylib
for o in "-install_name @rpath/x.dylib" "-Wl,-install_name,@rpath/x.dylib" "-Xlinker -install_name,@rpath/x.dylib" "-Wl,-dylib_install_name,x.dylib"; do
  run "$D" -dynamiclib k.o -o libk.dylib $o
  t "and one that was given stays the only one ($o)" no has -Wl,-install_name,@rpath/libk.dylib
done
# CMake, for a CUDA library of a compiler that is clang, joins the option and the name and leaves out the folder
# (Compiler/Clang-CUDA.cmake). clang has no joined form, and a bare name would not be found by the program's rpath
run "$D" -shared -install_namelibk.1.dylib -o libk.1.3.dylib k.o
t "the name CMake gives, joined to the option, is said as the linker takes it, and found by rpath" eval 'has -Wl,-install_name,@rpath/libk.1.dylib && no has -install_namelibk.1.dylib && no has -Wl,-install_name,@rpath/libk.1.3.dylib'
run "$D" -shared -install_name/opt/x/libk.1.dylib -o libk.dylib k.o
t "and one with its folder stays as it is" eval 'has -Wl,-install_name,/opt/x/libk.1.dylib && no has -Wl,-install_name,@rpath/libk.dylib'
run "$D" -bundle k.o -o k.so
t "a plug-in has no such name" no grep -q install_name "$T/argv"
FAKE_OS=Linux run "$D" -shared k.o -o libk.so
t "nor a library on Linux" no grep -q install_name "$T/argv"
# the system's CUDA (tools/cuda-sistema.sh): /usr/local/cuda, with the tree's compiler and a lib/ of its own, whose libraries say
# where they are. The tree, by its own path, stays what it was: an engine's package is made with it there too
C=$T/local/cuda; mkdir -p "$C" "$T/local/copy/lib"; ln -s ../runtime/libcudart.dylib "$T/local/copy/lib/libcudart.dylib"; ln -s "$T/local/copy/lib" "$C/lib"
for f in bin include nvvm nvg-compat; do ln -s "$S/$f" "$C/$f"; done; mkdir "$T/local/bin"; ln -s "$C/bin/nvcc" "$T/local/bin/nvcc"
run "$T/local/bin/nvcc" k.o -o prog
t "installed: it links with the system's libraries, and no rpath is needed" eval 'has "-L$C/lib" && no grep -q rpath "$T/argv"'
run "$T/local/bin/nvcc" -c k.cu -o k.o
t "and compiles with what is there" has "--cuda-path=$C"
run "$S/bin/nvcc" k.o -o prog
t "and the tree links with its own" eval 'has "-L$S/lib" && has "-Wl,-rpath,$REAL"'

FAKE_OS=Linux run "$D" -x cuda -c k.cu -o k.o
t "Linux: the tree and the architecture, none of the macOS options" eval 'has "--cuda-path=$S" && has --cuda-gpu-arch=sm_75 && no grep -q "isysroot\|nostdinc\|target-sdk-version\|UNSUPPORTED_LIBCPP" "$T/argv"'
FAKE_OS=Linux run "$D" k.o -o prog
t "Linux: no Mach-O linker option" eval 'has "-L$S/lib" && no grep -q rename_section "$T/argv"'

run "$D" --version
t "asking clang its version adds nothing" [ "$(cat "$T/argv" 2>/dev/null)" = --version ]

N=$S/bin/nvcc
run "$N" -v __cmake_determine_cuda
t "nvcc -v says where the tree is, as CMake reads it" eval '[ "$rc" = 0 ] && grep -Fxq "#\$ TOP=$S" "$T/out" && [ ! -e "$T/runs" ]'
t "and nothing else: CMake takes it for clang, which is what it is" no grep -q "Cuda compiler driver" "$T/out"
run "$N" --version
t "nvcc --version names the CUDA release, in the line NVIDIA's does (the crate Rust programs use counts them)" eval '[ "$(sed -n 4p "$T/out")" = "Cuda compilation tools, release 12.9, V12.9.79" ] && [ "$(sed -n 5p "$T/out" | cut -d/ -f1)" = "Build cuda_12.9.r12.9" ] && [ $(($(wc -l < "$T/out"))) = 5 ]'
t "the compiler that does the work, which is what CMake goes by, and what follows the last V is the version, as Meson reads it" eval \
  'grep -q "clang version 19\.1\.7" "$T/out" && no grep -q "Cuda compiler driver" "$T/out" && case "$(tr "\n" " " < "$T/out")" in *V12.9.79*V*) false ;; *V12.9.79*) ;; *) false ;; esac'
# where build systems look: a link in the system's folders, to a tree that is itself behind a link
mkdir -p "$T/usr/bin"; ln -s "$S" "$T/usr/cuda"; ln -s ../cuda/bin/nvcc "$T/usr/bin/nvcc"
run "$T/usr/bin/nvcc" -v __cmake_determine_cuda
t "through a link, the toolkit is where the link says" grep -Fxq "#\$ TOP=$T/usr/cuda" "$T/out"
run "$T/usr/bin/nvcc" -c k.cu -o k.o
t "and it compiles with it" eval 'has k.cu && has "--cuda-path=$T/usr/cuda"'
rm "$T/usr/bin/nvcc"; ln -s "$T/usr/cuda/bin/nvcc" "$T/usr/bin/nvcc"
run "$T/usr/bin/nvcc" -v __cmake_determine_cuda
t "the same when it names it whole" grep -Fxq "#\$ TOP=$T/usr/cuda" "$T/out"
run "$N" --help
t "nvcc --help names its options, which some build systems look for" eval '[ "$rc" = 0 ] && grep -q -- "-compress-mode" "$T/out" && [ ! -e "$T/argv" ]'
run "$N" --list-gpu-arch
t "nvcc --list-gpu-arch" eval 'grep -Fxq compute_75 "$T/out" && grep -Fxq compute_120 "$T/out" && no grep -q compute_70 "$T/out"'
run "$N" -code-ls
t "nvcc -code-ls" grep -Fxq sm_90 "$T/out"
NVCC_PREPEND_FLAGS="-O1 -DP" NVCC_APPEND_FLAGS="-DA" run "$N" -c k.cu -o k.o -DM
t "nvcc's own environment: options before and after the ones given" eval 'has -O1 && has -DP && has -DM && has -DA'
run "$N" -c h.cpp -o h.o
t "nvcc's host compiler finds the toolkit's headers in a C++ file" seq_ -isystem "$S/include"
run "$N" -c h.c -o h.o
t "and takes a C file for C" eval 'seq_ -x c h.c && no seq_ h.c -x none'   # clang says that nothing follows it
run "$N" -I=/a -L=/b -l=c -DX=f\\,g -c k.cu -o=k.o
t "nvcc's = after a letter, and its way of writing a comma" eval 'has -I/a && has -L/b && has -lc && has -DX=f,g && seq_ -o k.o'
run "$N" -v -c k.cu -o k.o
t "nvcc -v with something to compile is a verbose compile" eval 'has k.cu && has -v'
run "$N" -O3 -arch=sm_80 -use_fast_math -c k.cu -o k.o
t "nvcc compiles through the driver" eval 'has --cuda-gpu-arch=sm_80 && has -fcuda-flush-denormals-to-zero && has k.cu && has -O3'
run "$N" k.o -o prog
t "nvcc links the CUDA runtime itself" has -lcudart
run "$N" k.o -o prog -lcudart_static -ldl
t "once: a build system that names it, whichever it names, is enough" no has -lcudart
run "$N" k.o -o prog -cudart=none
t "and not when told not to" no grep -q "^-lcudart" "$T/argv"
run "$N" k.cu -o prog
t "nvcc compiling and linking in one step: the first CUDA pipeline too" eval 'has --no-offload-new-driver && has -lcudart'
mkdir -p "$T/cuda-build/LLVM-19.1.7-macOS-X64/bin"; printf '#!/bin/sh\necho setup-clang > "%s/argv"\n' "$T" > "$T/cuda-build/LLVM-19.1.7-macOS-X64/bin/clang++"; chmod +x "$T/cuda-build/LLVM-19.1.7-macOS-X64/bin/clang++"
NVG_CUDA_CLANG= run "$D" --version
t "with no clang named, the one tools/xnvg-cuda setup put next to the tree" has setup-clang
mkdir -p "$T/cuda-build/LLVM-20.1.7-macOS-X64/bin"; printf '#!/bin/sh\necho setup-clang-20 > "%s/argv"\n' "$T" > "$T/cuda-build/LLVM-20.1.7-macOS-X64/bin/clang++"; chmod +x "$T/cuda-build/LLVM-20.1.7-macOS-X64/bin/clang++"
ln -s "$T/cuda-build/LLVM-20.1.7-macOS-X64" "$S/llvm"
NVG_CUDA_CLANG= run "$D" --version
t "with two of them there, the one setup chose for this tree (its llvm link)" has setup-clang-20
rm -rf "$T/cuda-build" "$S/llvm"
NVG_CUDA_CLANG=$T/absent run "$D" -x cuda -c k.cu -o k.o
t "without a clang it says how to get one" eval '[ "$rc" = 2 ] && grep -q "xnvg-cuda setup" "$T/err"'

# __cluster_dims__: clang does not carry it to the device code (23.1.7 takes it and drops it without a word, 19 and 20
# do not know it), so the kernel would run with clusters of one block and reach memory that is not its own (Xid 13 on
# the card). The header the driver includes on CUDA compiles turns it into a compile error that says what to do. It
# is compiled here by the host compiler: the toolkit's definition first, as clang's CUDA wrapper leaves it, then our
# header, then the program
FIX=$H/../compat/nvg_cuda_clang_fix.h
printf '%s\n' '#define __cluster_dims__(...) __attribute__((cluster_dims(__VA_ARGS__)))' > "$T/hd.h"
printf '%s\n' 'void __cluster_dims__(2, 1, 1) k(float *p);' > "$T/cl.cpp"; printf '%s\n' 'void k(float *p);' > "$T/plain.cpp"
cxx() { rm -f "$T/argv"; ${CXX:-c++} -x c++ -w -include "$T/hd.h" -include "$FIX" "$@" > "$T/out" 2> "$T/err"; rc=$?; }
cxx -fsyntax-only "$T/cl.cpp"
t "a kernel declared with __cluster_dims__ does not compile, and the message says how to give the shape at launch" eval '[ "$rc" != 0 ] && grep -q "cudaLaunchAttributeClusterDimension" "$T/err" && grep -q "NVG_CUDA_CLUSTER_DIMS_AT_LAUNCH" "$T/err"'
cxx -fsyntax-only "$T/plain.cpp"
t "a program without __cluster_dims__ compiles as before" eval '[ "$rc" = 0 ]'
cxx -E -DNVG_CUDA_CLUSTER_DIMS_AT_LAUNCH "$T/cl.cpp"
t "with NVG_CUDA_CLUSTER_DIMS_AT_LAUNCH the declaration stays as the toolkit writes it" eval '[ "$rc" = 0 ] && grep -q "cluster_dims(2, 1, 1)" "$T/out"'

[ $fails = 0 ] && { echo "CUDA_DRIVER PASS $n checks"; exit 0; }
echo "CUDA_DRIVER FAIL $fails of $n"; exit 1
