#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# Host test of phase i of rt_probe (native/inproc/rt_probe_cuda_img.h) with stand-ins for Vulkan and libcuda
# (native/tests/test_rt_probe_cuda_img.c): no GPU. The phase runs what NVIDIA's Smooth Motion layer uses of CUDA, the
# 51 functions of tools/tanda/testdata/70-cuda/present-cuda.txt: twice on the primary context, then twice on a context
# of its own made by cuCtxCreate_v4 as the layer makes its own (on a Vulkan queue where the driver offers
# VK_NV_external_compute_queue, without one where it does not), and says each time whether the second use left more RM
# connections open than the first.
# Vulkan headers (with VK_NV_external_compute_queue): NVG_VULKAN_INCLUDE, else vendor-local/Vulkan-Headers.
# The whole output of the "same" scenario is tools/tanda/testdata/70-cuda/img-dos.txt and that of "nocig" is
# img-solo.txt, what tools/tanda/test_70_cuda.sh gives the batch's script to read: a line that changes here has to
# change there.
set -u
X=$(cd "$(dirname "$0")/../.." && pwd); T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
V=${NVG_VULKAN_INCLUDE:-$X/vendor-local/Vulkan-Headers/include}
die() { echo "RT_PROBE_CUDA_IMG FAIL: $*"; exit 1; }
[ -f "$V/vulkan/vulkan.h" ] || die "no Vulkan headers in $V (NVG_VULKAN_INCLUDE)"
grep -q 'VK_NV_external_compute_queue' "$V/vulkan/vulkan_core.h" || die "the Vulkan headers in $V do not have VK_NV_external_compute_queue"
${CC:-cc} -std=c11 -O1 -g -Wall -Wextra -Werror -Wno-missing-field-initializers -I"$V" -I"$X/native/inproc" \
  "$X/native/tests/test_rt_probe_cuda_img.c" -lm -o "$T/t" || die "the phase does not compile"
# run SCENARIO WANTED_STATUS: its lines in $T/out. Whatever the scenario, the phase leaves nothing of its own alive
# and uses nothing out of order (the stand-ins count both)
run() { "$T/t" "$1" > "$T/out" 2> "$T/err"; local r=$?; [ "$r" = "$2" ] || { cat "$T/out" "$T/err"; die "$1: exit status $r, wanted $2"; }
        [ ! -s "$T/err" ] || die "$1: wrote to stderr: $(head -2 "$T/err")"
        ! grep -q '^STANDIN ' "$T/out" || die "$1: $(grep -m1 '^STANDIN ' "$T/out")"
        grep -qxF 'STANDIN_LIVE objects=0 out of order=0' "$T/out" || die "$1: left objects alive: $(grep '^STANDIN_LIVE' "$T/out")"; }
linea() { grep -qxF -- "$2" "$T/out" || { grep -n -E 'RT_PROBE|^RES ' "$T/out"; die "$1: missing line: $2"; }; }
sin() { ! grep -qE -- "$2" "$T/out" || { grep -n -E -- "$2" "$T/out"; die "$1: a line that must not be there: $2"; }; }
cuenta() { [ "$(grep -cE -- "$2" "$T/out")" = "$3" ] || { grep -n -E -- "$2" "$T/out"; die "$1: wanted $3 lines of: $2"; }; }
Q="'"
MISC='misc PASS devices 1 (0), device 0 is "Stand-in GPU" (0), UUID bytes that are Vulkan'"$Q"'s 16/16 (0), error 0 is "no error" (0), error 2 is "out of memory" (0)'
EVENTS='events PASS words 1024/1024, 0.250 ms between the two events'
CAPTURE='capture PASS stream capturing 0 -> 1 -> 0, untouched while recording 2048/2048, graph: words 1024/1024 and 1024/1024, launched again 1024/1024 and 1024/1024'
ARRAY='array PASS 48x20 floats copied in 2D, linear samples 940/940, first 3.50 (texels 0 and 7)'
IMAGE='image PASS 96x40 RGBA8, any memory: Vulkan -> texture 3840/3840, 2D copy out 3840/3840, surface -> Vulkan 3840/3840'
TARGET='target PASS 96x40 RGBA8, its own memory: Vulkan -> texture 3840/3840, 2D copy out 3840/3840, surface -> Vulkan 3840/3840'
CIG='cig PASS queue data 96 bytes, CUDA says CIG with Vulkan 1, the context'"$Q"'s CIG limit 1'
CONTEXT='context PASS cuCtxCreate_v4 on a queue of the VkDevice, popped ours, then none, pushed back ours'
NOCIG='cig SKIP the driver does not offer VK_NV_external_compute_queue (3 device extensions; CUDA says CIG with Vulkan 0)'
ALONE='context PASS cuCtxCreate_v4 without a queue, popped ours, then none, pushed back ours'
SEMAPHORE='semaphore PASS CUDA signal -> Vulkan wait (its copy 1920/1920 words), Vulkan signal -> CUDA wait'
IGUAL='fds 29 -> 29, sockets 5 -> 5, threads 3 -> 3'
# pasa TAG...: every subtest of those passes has its PASS line (misc on the primary context; on its own context, that
# it shares a queue and how it was made, or with SOLO=1 that the driver offers no queue and how it was made)
SOLO=
pasa() { local s=$1 t; shift; for t in "$@"; do
           case $t,$SOLO in CUDA_IMG*) linea "$s" "RT_PROBE $t $MISC";; *,) linea "$s" "RT_PROBE $t $CIG"; linea "$s" "RT_PROBE $t $CONTEXT";;
             *) linea "$s" "RT_PROBE $t $NOCIG"; linea "$s" "RT_PROBE $t $ALONE";; esac
           linea "$s" "RT_PROBE $t $EVENTS"; linea "$s" "RT_PROBE $t $CAPTURE"; linea "$s" "RT_PROBE $t $ARRAY"; linea "$s" "RT_PROBE $t $IMAGE"; linea "$s" "RT_PROBE $t $TARGET"; linea "$s" "RT_PROBE $t $SEMAPHORE"
         done; }

# everything works, and each second time leaves what its first left: the library's one-time state is not a leak
run same 0
pasa same CUDA_IMG CUDA_IMG2 CUDA_OWN CUDA_OWN2
sin same 'RT_PROBE CUDA_OWN2? misc|RT_PROBE CUDA_IMG2? (context|cig)|REFUSED|FAIL|LEAK|SKIP'
for m in device_created before_misc before_events before_capture before_array before_image before_target before_semaphore after_interop buffers_freed ctx_destroyed; do
  cuenta same "^RES img_$m fds=" 1; cuenta same "^RES img_${m}_2 fds=" 1
done
for m in device_created before_context before_events before_capture before_array before_image before_target before_semaphore after_interop buffers_freed ctx_destroyed; do
  cuenta same "^RES own_$m fds=" 1; cuenta same "^RES own_${m}_2 fds=" 1
done
cuenta same '^RES own_before_misc' 0
# on the primary context: the device, its context, the mapped host buffer, and all of it gone but the library's 3
linea same 'RES start fds=29 sockets=5 rm_live=46 threads=3 rss_mb=480.0'
linea same 'RES img_device_created fds=32 sockets=5 rm_live=93 threads=8 rss_mb=480.0'
linea same 'RES img_before_events fds=47 sockets=14 rm_live=123 threads=11 rss_mb=480.0'
linea same 'RES img_before_target fds=47 sockets=14 rm_live=124 threads=11 rss_mb=480.0'
linea same 'RES img_buffers_freed fds=47 sockets=14 rm_live=123 threads=11 rss_mb=480.0'
linea same 'RES img_ctx_destroyed fds=32 sockets=5 rm_live=93 threads=8 rss_mb=480.0'
linea same 'RES after_cuda_img fds=29 sockets=5 rm_live=49 threads=3 rss_mb=480.0'
linea same 'RES after_cuda_img_2 fds=29 sockets=5 rm_live=49 threads=3 rss_mb=480.0'
linea same "RT_PROBE CUDA_IMG again PASS rm_live 49 -> 49, $IGUAL"
# on its own context, here on a queue: the context is made after the queue and destroyed before it and before the device
linea same 'RES own_before_context fds=32 sockets=5 rm_live=93 threads=8 rss_mb=480.0'
linea same 'RES own_before_events fds=48 sockets=14 rm_live=118 threads=11 rss_mb=480.0'
linea same 'RES own_ctx_destroyed fds=33 sockets=5 rm_live=97 threads=8 rss_mb=480.0'
linea same 'RES after_cuda_own fds=29 sockets=5 rm_live=51 threads=3 rss_mb=480.0'
linea same 'RES after_cuda_own_2 fds=29 sockets=5 rm_live=51 threads=3 rss_mb=480.0'
linea same "RT_PROBE CUDA_OWN again PASS rm_live 51 -> 51, $IGUAL"
cuenta same '^RT_PROBE CUDA_(IMG|OWN) again ' 2
cuenta same '^vkCreateDevice\(2 extensions\)' 2; cuenta same '^vkCreateDevice\(3 extensions\)' 2
# the two sides hand over to each other once in each pass, in this order
cuenta same ': Vulkan waits on CUDA.s signal and signals back: submit -> fence 0 in 0.12 ms$' 4
linea same 'cuda img: exportable image 96x40 RGBA8 (allocation 16384, any memory), fd 60'
linea same 'cuda own: exportable target 96x40 RGBA8 (allocation 16384, its own memory), fd 60'
# in order: the first time, the second, its verdict, and only then its own context's two times and verdict
awk '/^RES after_cuda_img fds=/{a=NR} /CUDA_IMG2|^RES img_.*_2 fds=/{if(!a)bad=1} /^RES after_cuda_img_2 fds=/{b=NR} /^RT_PROBE CUDA_IMG again /{if(!b)bad=1; c=NR}
     /CUDA_OWN|^RES own_/{if(!c)bad=1} /^RES after_cuda_own fds=/{d=NR} /CUDA_OWN2|^RES own_.*_2 fds=/{if(!d)bad=1} /^RES after_cuda_own_2 fds=/{e=NR}
     /^RT_PROBE CUDA_OWN again /{if(!e)bad=1} END{exit bad?1:0}' "$T/out" || die "same: the passes' lines are out of order"
cmp -s "$T/out" "$X/tools/tanda/testdata/70-cuda/img-dos.txt" || { diff "$T/out" "$X/tools/tanda/testdata/70-cuda/img-dos.txt" | head -6; die "the same scenario is no longer tools/tanda/testdata/70-cuda/img-dos.txt"; }

# one connection more per context made by cuCtxCreate_v4: a leak of those passes only, and the phase fails
run leak 1
pasa leak CUDA_IMG CUDA_IMG2 CUDA_OWN CUDA_OWN2
linea leak "RT_PROBE CUDA_IMG again PASS rm_live 49 -> 49, $IGUAL"
linea leak 'RES after_cuda_own fds=29 sockets=5 rm_live=52 threads=3 rss_mb=480.0'
linea leak 'RES after_cuda_own_2 fds=29 sockets=5 rm_live=53 threads=3 rss_mb=480.0'
linea leak "RT_PROBE CUDA_OWN again LEAK rm_live 52 -> 53, $IGUAL"

# a driver that does not offer the extension (NVIDIA's 620.85.02 for Linux): the sharing is said as not run, no device
# is asked with the extension, and the context is made without a queue: everything runs on it, twice, and nothing fails
run nocig 0
SOLO=1; pasa nocig CUDA_IMG CUDA_IMG2 CUDA_OWN CUDA_OWN2; SOLO=
linea nocig "RT_PROBE CUDA_IMG again PASS rm_live 49 -> 49, $IGUAL"
linea nocig 'RES own_before_events fds=47 sockets=14 rm_live=114 threads=11 rss_mb=480.0'
linea nocig 'RES own_ctx_destroyed fds=32 sockets=5 rm_live=93 threads=8 rss_mb=480.0'
linea nocig "RT_PROBE CUDA_OWN again PASS rm_live 49 -> 49, $IGUAL"
sin nocig 'REFUSED|FAIL|LEAK|CUDA_OWN2? cig PASS|on a queue'
cuenta nocig ' SKIP ' 2
cuenta nocig '^vkCreateDevice\(2 extensions\)' 4; cuenta nocig '^vkCreateDevice\(3 extensions\)' 0
cmp -s "$T/out" "$X/tools/tanda/testdata/70-cuda/img-solo.txt" || { diff "$T/out" "$X/tools/tanda/testdata/70-cuda/img-solo.txt" | head -6; die "the nocig scenario is no longer tools/tanda/testdata/70-cuda/img-solo.txt"; }

# a driver that names the extension and gives no queue: the sharing is refused before any device, and nothing runs
run noqueue 4
pasa noqueue CUDA_IMG CUDA_IMG2
linea noqueue 'RT_PROBE CUDA_OWN cig REFUSED the driver offers VK_NV_external_compute_queue and gives no queue: queue data 0 bytes, 0 queues'
linea noqueue 'RT_PROBE CUDA_OWN again SKIP the first time ended with 4'
sin noqueue 'CUDA_OWN2|^RES own_|CUDA_OWN (context|events|capture|array|image|target|semaphore)'
cuenta noqueue '^vkCreateDevice' 2

# CUDA refuses the context on the queue: no other context is made in its place, and the queue and the device are destroyed
run refused 4
pasa refused CUDA_IMG CUDA_IMG2
linea refused 'RT_PROBE CUDA_OWN cig REFUSED cuCtxCreate_v4(&ctx, &cp, 0, cdev) = 801 (CUDA_ERROR_NOT_SUPPORTED)'
linea refused 'RT_PROBE CUDA_OWN again SKIP the first time ended with 4'
sin refused 'CUDA_OWN2|CUDA_OWN (context|events|capture|array|image|target|semaphore)|^RES after_cuda_own'
cuenta refused '^vkCreateDevice' 3
linea refused 'RES done fds=29 sockets=5 rm_live=49 threads=3 rss_mb=480.0'

# no queues, and CUDA refuses the context without one too: that is the context's refusal, not the sharing's
run refused3 4
pasa refused3 CUDA_IMG CUDA_IMG2
linea refused3 "RT_PROBE CUDA_OWN $NOCIG"
linea refused3 'RT_PROBE CUDA_OWN context REFUSED cuCtxCreate_v4(&ctx, &cp, 0, cdev) = 801 (CUDA_ERROR_NOT_SUPPORTED)'
linea refused3 'RT_PROBE CUDA_OWN again SKIP the first time ended with 4'
sin refused3 'CUDA_OWN2|CUDA_OWN (events|capture|array|image|target|semaphore)|^RES after_cuda_own'
cuenta refused3 '^vkCreateDevice' 3
linea refused3 'RES done fds=29 sockets=5 rm_live=49 threads=3 rss_mb=480.0'

# the second time fails one step: said under its own name, the subtests around it still run, and the other pair is its own
run refused2 4
pasa refused2 CUDA_IMG CUDA_OWN CUDA_OWN2
linea refused2 "RT_PROBE CUDA_IMG2 $IMAGE"
linea refused2 'RT_PROBE CUDA_IMG2 target REFUSED cuExternalMemoryGetMappedMipmappedArray(&mip, xm, &mm) = 999 (CUDA_ERROR_UNKNOWN)'
linea refused2 'RT_PROBE CUDA_IMG again FAIL the second time ended with 4'
linea refused2 "RT_PROBE CUDA_OWN again PASS rm_live 51 -> 51, $IGUAL"
sin refused2 'CUDA_IMG target REFUSED|CUDA_IMG again (PASS|LEAK)|CUDA_IMG2 target PASS'

# calls that answer 0 with wrong data: every subtest says FAIL with what it saw, on both kinds of context
run wrong 1
for t in CUDA_IMG CUDA_OWN; do
  linea wrong "RT_PROBE $t events FAIL words 1024/1024, -0.250 ms between the two events"
  linea wrong "RT_PROBE $t capture FAIL stream capturing 0 -> 1 -> 0, untouched while recording 0/2048, graph: words 1024/1024 and 1024/1024, launched again 1024/1024 and 1024/1024"
  linea wrong "RT_PROBE $t array FAIL 48x20 floats copied in 2D, linear samples 0/940, first 7.00 (texels 0 and 7)"
  linea wrong "RT_PROBE $t semaphore FAIL CUDA signal -> Vulkan wait (its copy 0/1920 words), Vulkan signal -> CUDA wait"
  linea wrong "RT_PROBE $t again SKIP the first time ended with 1"
done
# of the three checks of an image, one wrong at a time, then all three
linea wrong 'RT_PROBE CUDA_IMG image FAIL 96x40 RGBA8, any memory: Vulkan -> texture 3840/3840, 2D copy out 3840/3840, surface -> Vulkan 0/3840'
linea wrong 'RT_PROBE CUDA_IMG target FAIL 96x40 RGBA8, its own memory: Vulkan -> texture 3840/3840, 2D copy out 0/3840, surface -> Vulkan 3840/3840'
linea wrong 'RT_PROBE CUDA_OWN image FAIL 96x40 RGBA8, any memory: Vulkan -> texture 0/3840, 2D copy out 3840/3840, surface -> Vulkan 3840/3840'
linea wrong 'RT_PROBE CUDA_OWN target FAIL 96x40 RGBA8, its own memory: Vulkan -> texture 0/3840, 2D copy out 0/3840, surface -> Vulkan 0/3840'
linea wrong 'RT_PROBE CUDA_IMG misc FAIL devices 1 (0), device 0 is "Stand-in GPU" (0), UUID bytes that are Vulkan'"$Q"'s 16/16 (0), error 0 is "no error" (0), error 2 is "no error" (0)'
linea wrong 'RT_PROBE CUDA_OWN cig FAIL queue data 96 bytes, CUDA says CIG with Vulkan 1, the context'"$Q"'s CIG limit 0'
linea wrong "RT_PROBE CUDA_OWN $CONTEXT"
cuenta wrong ' PASS ' 1; sin wrong 'CUDA_IMG2|CUDA_OWN2'

# the device and the context are not what a layer needs: CUDA's device has another UUID than Vulkan's, and pushing the
# context does not make it current. Only those two subtests say FAIL, and the rest still runs on the context
run wrong2 1
linea wrong2 'RT_PROBE CUDA_IMG misc FAIL devices 1 (0), device 0 is "Stand-in GPU" (0), UUID bytes that are Vulkan'"$Q"'s 15/16 (0), error 0 is "no error" (0), error 2 is "out of memory" (0)'
linea wrong2 "RT_PROBE CUDA_OWN $CIG"
linea wrong2 'RT_PROBE CUDA_OWN context FAIL cuCtxCreate_v4 on a queue of the VkDevice, popped ours, then none, pushed back none'
for t in CUDA_IMG CUDA_OWN; do
  linea wrong2 "RT_PROBE $t $EVENTS"; linea wrong2 "RT_PROBE $t $CAPTURE"; linea wrong2 "RT_PROBE $t $ARRAY"; linea wrong2 "RT_PROBE $t $IMAGE"; linea wrong2 "RT_PROBE $t $TARGET"; linea wrong2 "RT_PROBE $t $SEMAPHORE"
  linea wrong2 "RT_PROBE $t again SKIP the first time ended with 1"
done
cuenta wrong2 ' FAIL ' 2; sin wrong2 'CUDA_IMG2|CUDA_OWN2|REFUSED'

# a context that stays current after it is popped, and a pop that hands back another context: the context's subtest
# alone says so, each with what it saw
for k in "wrong3:popped ours, then ours" "wrong4:popped another, then none"; do
  s=${k%%:*}
  run "$s" 1
  pasa "$s" CUDA_IMG CUDA_IMG2
  linea "$s" "RT_PROBE CUDA_IMG again PASS rm_live 49 -> 49, $IGUAL"
  linea "$s" "RT_PROBE CUDA_OWN $CIG"
  linea "$s" "RT_PROBE CUDA_OWN context FAIL cuCtxCreate_v4 on a queue of the VkDevice, ${k#*:}, pushed back ours"
  linea "$s" "RT_PROBE CUDA_OWN $EVENTS"; linea "$s" "RT_PROBE CUDA_OWN $SEMAPHORE"
  linea "$s" 'RT_PROBE CUDA_OWN again SKIP the first time ended with 1'
  cuenta "$s" ' FAIL ' 1; sin "$s" 'CUDA_OWN2|REFUSED'
done
echo "RT_PROBE_CUDA_IMG PASS"
