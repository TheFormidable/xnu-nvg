#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
# test_viewport.sh OGKM_TREE OUT: applies kernel/display/patches/*viewport*.patch to a copy of nvkms-kapi.c and runs
# test_viewport.c against it (Linux, CPU only). The OGKM tree is not modified.
set -euo pipefail
H=$(cd "$(dirname "$0")" && pwd); T=$(cd "${1:?OGKM_TREE}" && pwd); mkdir -p "${2:?OUT}"; O=$(cd "$2" && pwd)
M=$T/src/nvidia-modeset
rm -rf "$O/patched"; mkdir -p "$O/patched/kapi/src"; cp "$M/kapi/src/nvkms-kapi.c" "$O/patched/kapi/src/"
for p in "$H"/../patches/*viewport*.patch; do patch -s -p1 -d "$O/patched" < "$p"; done
cd "$M"
# NVIDIA's own compile line for this unit, so the test sees the same headers and defines as the driver
line=$(make -n -B NV_VERBOSE=1 CC=__CC__ CXX=__CXX__ TARGET_OS=Linux TARGET_ARCH=x86_64 OUTPUTDIR="$O/mk" 2>/dev/null |
       grep -E '^__CC__ .* -c kapi/src/nvkms-kapi\.c ' | head -1)
flags=$(echo "$line" | sed -E 's/^__CC__ //; s/ -c kapi\/src\/nvkms-kapi\.c.*//; s/ -mcmodel=kernel//; s/ -mindirect-branch[^ ]*//g; s/ -mfunction-return=[^ ]+//; s/ -fcf-protection=[^ ]+//; s/ -MMD -MF [^ ]+ -MP -MT [^ ]+//')
eval "${CC:-gcc} $flags -w -ffunction-sections -iquote '$O/patched/kapi/src' -iquote kapi/src -c '$H/test_viewport.c' -o '$O/test_viewport.o'"
# the rest of KAPI is never called on these paths
${CC:-gcc} -no-pie -Wl,--gc-sections -Wl,--unresolved-symbols=ignore-all -o "$O/test_viewport" "$O/test_viewport.o"
"$O/test_viewport"
