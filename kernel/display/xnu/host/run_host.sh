#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
# NVGDisplay D1 host harness: build NVIDIA's NVKMS core (unmodified, its own compile lines from D0 with the kernel
# code-model flags dropped) for the host, link it with the display layer, NVGRM's pthread nvxnu_kpi stand-in and
# test_nvgd.c, and run it. The layer and the test run under ASan/UBSan/LSan.
# usage: run_host.sh <ogkm-tree> <d0-out> <out>
set -euo pipefail
T=$(cd "$1" && pwd); D=$(cd "$2" && pwd); mkdir -p "$3"; O=$(cd "$3" && pwd)
X=$(cd "$(dirname "$0")/.." && pwd); K=$(cd "$X/../../xnu" && pwd)
# NVIDIA builds NVKMS with gcc on Linux; its ASan runtime is the one usually installed
CC=${CC:-gcc}; CXX=${CXX:-g++}; J=${J:-$(getconf _NPROCESSORS_ONLN)}
HOSTDROP='s/ -mcmodel=kernel//; s/ -mindirect-branch=[^ ]+//; s/ -mindirect-branch-register//; s/ -mfunction-return=[^ ]+//; s/ -fcf-protection=[^ ]+//; s/ -mno-3dnow//; s/ -fno-pic//; s/ -MMD -MF [^ ]+ -MP -MT [^ ]+//; s/ -O2/ -O1 -g/g'
cd "$T/src/nvidia-modeset"
mkdir -p "$O/core"
# the NVKMS core, as on Linux, built as host objects
while IFS= read -r line; do
  kind=C; case "$line" in __CXX__*) kind=CXX;; esac
  src=$(echo "$line" | sed -E 's/.* -c ([^ ]+\.(c|cpp)) .*/\1/')
  flags=$(echo "$line" | sed -E 's/^__(CC|CXX)__ //; s/ -c [^ ]+\.(c|cpp) .*//' | sed -E "$HOSTDROP")
  obj=$O/core/$(echo "$src" | sed 's/^\.\.\//common_/' | tr '/' '_' | sed -E 's/\.(c|cpp)$/.o/')
  printf '%s\0%s\0%s\0%s\0' "$kind" "$flags" "$src" "$obj"
done < "$D/compile-lines.txt" > "$O/jobs.bin"
export CC CXX
: > "$O/core-errors.log"
xargs -0 -n4 -P "$J" sh -c 'if [ "$0" = CXX ]; then C=$CXX; else C=$CC; fi; eval "$C -fPIE $1 -Wno-unused-command-line-argument -c $2 -o $3"' < "$O/jobs.bin" 2>>"$O/core-errors.log"
for a in turing ampere hopper blackwell gb20x; do
  if [ "$(uname -s)" = Darwin ]; then
    # Apple's assembler consumes Mach-O section names and has no ELF .note.GNU-stack section.
    # Mach-O's C ABI prefixes C identifiers with one underscore; emit the corresponding assembler names here.
    printf '\t.section __TEXT,__const\n\t.globl __binary_%s_shaders_xz_start\n\t.globl __binary_%s_shaders_xz_end\n\t.p2align 4\n__binary_%s_shaders_xz_start:\n\t.incbin "%s"\n__binary_%s_shaders_xz_end:\n' \
      "$a" "$a" "$a" "$D/${a}_shaders.xz" "$a" > "$O/${a}_shaders.s"
  else
    printf '\t.section .rodata\n\t.globl _binary_%s_shaders_xz_start\n\t.globl _binary_%s_shaders_xz_end\n\t.p2align 4\n_binary_%s_shaders_xz_start:\n\t.incbin "%s"\n_binary_%s_shaders_xz_end:\n\t.section .note.GNU-stack,"",@progbits\n' \
      "$a" "$a" "$a" "$D/${a}_shaders.xz" "$a" > "$O/${a}_shaders.s"
  fi
  $CC -c "$O/${a}_shaders.s" -o "$O/core/${a}_shaders.o"
done
echo "D1 host core objects $(ls "$O/core" | wc -l)"
# the layer and the test, with the core's own flags (those of src/nvkms.c) and sanitizers
FL=$(grep -F ' -c src/nvkms.c ' "$D/compile-lines.txt" | head -1 | sed -E 's/^__CC__ //; s/ -c [^ ]+\.c .*//' | sed -E "$HOSTDROP")
SAN="-fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer"
objs=()
for f in "$X"/src/nvgd_os.c "$X"/src/nvgd_q.c "$X"/src/nvgd_fb.c "$X"/src/nvgd_console.c "$X"/host/test_nvgd.c; do
  o=$O/$(basename "$f" .c).o
  eval "$CC -fPIE $SAN -DNVGD_HOST_TEST $FL -I $T -I $T/src/nvidia/arch/nvalloc/unix/include -I $X/include -I $X/src -I $K/include -Wall -Wno-unused-command-line-argument -Werror -c $f -o $o"
  objs+=("$o")
done
$CC -fPIE $SAN -g -Wall -Werror -I "$X/include" -c "$X/host/nvgd_kpi_host.c" -o "$O/nvgd_kpi_host.o"
$CC -fPIE $SAN -g -Wall -I "$K/include" -c "$K/host/nvxnu_kpi_host.c" -o "$O/nvxnu_kpi_host.o"
$CXX $SAN -o "$O/test_nvgd" "${objs[@]}" "$O/nvgd_kpi_host.o" "$O/nvxnu_kpi_host.o" "$O"/core/*.o -lpthread
"$O/test_nvgd"
