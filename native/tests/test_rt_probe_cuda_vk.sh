#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# Host test of phase v of rt_probe (native/inproc/rt_probe_cuda_vk.h) with stand-ins for Vulkan and libcuda
# (native/tests/test_rt_probe_cuda_vk.c): no GPU. The phase runs twice in one process and says whether the second time
# left more RM connections open than the first. Vulkan headers: NVG_VULKAN_INCLUDE, else vendor-local/Vulkan-Headers.
set -u
X=$(cd "$(dirname "$0")/../.." && pwd); T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
V=${NVG_VULKAN_INCLUDE:-$X/vendor-local/Vulkan-Headers/include}
die() { echo "RT_PROBE_CUDA_VK FAIL: $*"; exit 1; }
[ -f "$V/vulkan/vulkan.h" ] || die "no Vulkan headers in $V (NVG_VULKAN_INCLUDE)"
${CC:-cc} -std=c11 -O1 -g -Wall -Wextra -Werror -Wno-missing-field-initializers -I"$V" -I"$X/native/inproc" \
  "$X/native/tests/test_rt_probe_cuda_vk.c" -o "$T/t" || die "the phase does not compile"
# run SCENARIO WANTED_STATUS: its lines in $T/out
run() { "$T/t" "$1" > "$T/out" 2> "$T/err"; local r=$?; [ "$r" = "$2" ] || { cat "$T/out" "$T/err"; die "$1: exit status $r, wanted $2"; }
        [ ! -s "$T/err" ] || die "$1: wrote to stderr: $(head -2 "$T/err")"; }
linea() { grep -qxF -- "$2" "$T/out" || { grep -n -E 'RT_PROBE|^RES ' "$T/out"; die "$1: missing line: $2"; }; }
sin() { ! grep -qE -- "$2" "$T/out" || { grep -n -E -- "$2" "$T/out"; die "$1: a line that must not be there: $2"; }; }
cuenta() { [ "$(grep -cE -- "$2" "$T/out")" = "$3" ] || { grep -n -E -- "$2" "$T/out"; die "$1: wanted $3 lines of: $2"; }; }
MARCAS="vk_device_created before_vk_interop after_vk_memory after_vk_semaphore after_vk_interop after_vk_buffers_freed after_vk_ctx_release after_cuda_vk"
MEM='memory PASS CUDA->Vulkan 1024/1024, Vulkan->CUDA 1024/1024, device pointer 0x333000000'
SEM='semaphore PASS CUDA signal -> Vulkan wait, Vulkan signal -> CUDA wait'

# the second time leaves what the first left: the first time's 3 are the library's one-time state
run same 0
linea same "RT_PROBE CUDA_VK $MEM"; linea same "RT_PROBE CUDA_VK $SEM"
linea same "RT_PROBE CUDA_VK2 $MEM"; linea same "RT_PROBE CUDA_VK2 $SEM"
for m in $MARCAS; do cuenta same "^RES $m fds=" 1; cuenta same "^RES ${m}_2 fds=" 1; done
# the first time keeps its marks as they were (the batch reads them by name)
linea same 'RES vk_device_created fds=32 sockets=5 rm_live=93 threads=8 rss_mb=480.0'
linea same 'RES before_vk_interop fds=47 sockets=14 rm_live=123 threads=11 rss_mb=480.0'
linea same 'RES after_vk_memory fds=47 sockets=14 rm_live=124 threads=11 rss_mb=480.0'
linea same 'RES after_vk_buffers_freed fds=47 sockets=14 rm_live=123 threads=11 rss_mb=480.0'
linea same 'RES after_cuda_vk fds=29 sockets=5 rm_live=49 threads=3 rss_mb=480.0'
linea same 'RES after_cuda_vk_2 fds=29 sockets=5 rm_live=49 threads=3 rss_mb=480.0'
linea same 'RT_PROBE CUDA_VK again PASS rm_live 49 -> 49, fds 29 -> 29, threads 3 -> 3'
cuenta same '^RT_PROBE CUDA_VK again ' 1
# every line of the second time comes after the first time's last mark, and the verdict after the second's
awk '/^RES after_cuda_vk fds=/{a=NR} /CUDA_VK2|_2 fds=/{if(!a)bad=1} /^RES after_cuda_vk_2 fds=/{b=NR} /^RT_PROBE CUDA_VK again /{if(!b)bad=1} END{exit bad?1:0}' "$T/out" || die "same: the second time's lines are out of order"

# one connection more per VkDevice: a leak, and the phase fails
run leak 1
linea leak "RT_PROBE CUDA_VK $MEM"; linea leak "RT_PROBE CUDA_VK2 $MEM"
linea leak 'RES after_cuda_vk fds=29 sockets=5 rm_live=50 threads=3 rss_mb=480.0'
linea leak 'RES after_cuda_vk_2 fds=29 sockets=5 rm_live=51 threads=3 rss_mb=480.0'
linea leak 'RT_PROBE CUDA_VK again LEAK rm_live 50 -> 51, fds 29 -> 29, threads 3 -> 3'

# the second time fails a step: said under its own name, never as the first time's result
run refused2 4
linea refused2 "RT_PROBE CUDA_VK $MEM"
linea refused2 'RT_PROBE CUDA_VK2 memory REFUSED cuImportExternalMemory(&xm, &md) = 999 (CUDA_ERROR_UNKNOWN)'
linea refused2 "RT_PROBE CUDA_VK2 $SEM"
linea refused2 'RT_PROBE CUDA_VK again FAIL the second time ended with 4'
sin refused2 'CUDA_VK memory REFUSED|CUDA_VK again (PASS|LEAK)'

# the first time fails: nothing to compare, and no second device
run refused1 4
linea refused1 'RT_PROBE CUDA_VK memory REFUSED cuImportExternalMemory(&xm, &md) = 999 (CUDA_ERROR_UNKNOWN)'
linea refused1 'RT_PROBE CUDA_VK again SKIP the first time ended with 4'
sin refused1 'CUDA_VK2|_2 fds='
cuenta refused1 '^vkCreateDevice' 1
echo "RT_PROBE_CUDA_VK PASS"
