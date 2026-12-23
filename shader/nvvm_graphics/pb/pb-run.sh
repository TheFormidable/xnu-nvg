#!/bin/bash
# shader/nvvm_graphics/pb/pb-run.sh TAG [SECONDS] : the S3 probe (test_pipeline_binary.c) on the RTX 5050 through this
# checkout's build/libnvg_vulkan.dylib, in three processes, all under the guard of tools/cuinit/rt-probe-run.sh (WindowServer PID
# and start time, 30 NVRM/NVAccel fault counters before and after the whole run; any change is exit 10):
#   a  P0 P1 P2 P4   export the pipeline and shader-object binaries, re-import them in the same process
#   b  P0 P1 P2 P3 P4  the same plus a pipeline from binaries with no SPIR-V module (NVG_PB_NOSPIRV=1)
#   c  P5            a new process: a pipeline from a's pb-0.{key,bin} alone, no SPIR-V module
# With PB_HOOK=1 every process runs under the air2nvvm hook in capture mode (NVG_LINK_INTERPOSE, no map): the hook
# saves the driver's GLVC and NVuc of every compile and the lowering input with its pipeline layout (LOWERDUMP) in
# <run>/hook-<x>/, and logs each SPIR-V lowering, so the blobs
# can be searched for the NVuc and b/c show whether a binary re-import lowers any SPIR-V. NVIDIA's disk cache is off.
# Results: shader/nvvm_graphics/pb/runs/TAG/{env.txt, a/ b/ c/ with probe.log, pb-*.key/bin, so-0.bin}.
set -u
X=$(cd "$(dirname "$0")/../../.." && pwd)
P=$X/shader/nvvm_graphics/pb
T=${1:?tag}; S=${2:-60}
D=$P/runs/$T
[ -e "$D" ] && { echo "pb-run.sh: $D exists"; exit 2; }
bash "$P/build_macos.sh" || exit 2
H=""
if [ "${PB_HOOK:-0}" = 1 ]; then bash "$X/shader/nvvm_graphics/interpose/build_macos.sh" || exit 2; H=$X/build/libair2nvvm_hook.dylib; fi
mkdir -p "$D" || exit 2
FAULTS="nvrm_xid_count nvrm_chan_recovered nvrm_chan_gave_up nvrm_chan_dropped nvrm_bugchecks nvrm_rm_asserts
 nvrm_rc_refused nvrm_rc_wait_timeouts nvrm_nano_leaked nvrm_nano_bad_handle nvrm_dma_fail nvrm_dma_leaked nvrm_kmap_nomem
 nvrm_bh_stuck nvrm_wq_abandoned nvrm_wq_enq_fail nvrm_evt_post_drain_stuck nvrm_isr_skipped nvrm_fence_wait_dead
 nvrm_fence_wait_timeout nvrm_fence_wait_aborted nvrm_fence_expired_gpu nvrm_fence_end_chan_err nvrm_fence_map_fail
 nvaccel_surface_fence_dead nvaccel_surface_fence_timeouts nvaccel_surface_fence_errors nvaccel_iop_fail
 nvaccel_vm_refused nvrmfb_flip_latch_timeouts"
counters() { for n in $FAULTS; do printf '%s=%s ' "$n" "$(sysctl -n debug.$n 2>/dev/null || echo absent)"; done; }
ws() { pid=$(pgrep -x WindowServer | head -1); echo "$pid $(ps -o lstart= -p "$pid" 2>/dev/null)"; }
B=$X/build/test_pipeline_binary; ICD=$X/build/libnvg_vulkan.dylib
w0=$(ws); c0=$(counters)
{ echo "probe $(shasum -a256 "$B" | cut -c1-64)"; echo "icd $(shasum -a256 "$ICD" | cut -c1-64)"
  [ -n "$H" ] && echo "hook $(shasum -a256 "$H" | cut -c1-64)"
  echo "commit $(git -C "$X" rev-parse HEAD) $(git -C "$X" status --short | wc -l | tr -d ' ') dirty"
  env | grep -E '^(NVG_|PB_)' | sed 's/^/env /'
  echo "windowserver before: $w0"; echo "counters before: $c0"; } > "$D/env.txt"
rc_all=0
one() {  # one <x> [env...]
  local x=$1; shift
  mkdir -p "$D/$x" "$D/hook-$x"
  ( cd "$D/$x" && env __GL_SHADER_DISK_CACHE=0 __GL_SHADER_DISK_CACHE_PATH="$D/hook-$x/glcache" \
      ${H:+NVG_LINK_INTERPOSE=$H NVG_AIR2NVVM_DIR=$D/hook-$x NVG_AIR2NVVM_MAP= NVG_AIR2NVVM_LOWERDUMP=1 NVG_INPROC_QUIET=} "$@" \
      "$X/tools/run_to.sh" "$S" "$B" "$ICD" > "$D/$x/probe.log" 2>&1 )
  local rc=$?
  echo "== $x rc=$rc"; grep -E '^(P[0-9]|PB )' "$D/$x/probe.log" | cut -c1-240
  [ -n "$H" ] && echo "hook $x: $(grep -c 'AIR2NVVM lower' "$D/$x/probe.log") SPIR-V lowerings"
  [ $rc = 0 ] || rc_all=$rc
  [ $rc = 3 ] && return 1   # uncertain GPU state: no further process
  return 0
}
one a && one b NVG_PB_NOSPIRV=1 && { [ -f "$D/a/pb-0.bin" ] && one c NVG_PB_IN="$D/a/pb-0" NVG_PB_NOSPIRV=1 || echo "== c skipped: a wrote no pb-0"; }
w1=$(ws); c1=$(counters)
{ echo "rc $rc_all"; echo "windowserver after: $w1"; echo "counters after: $c1"; } >> "$D/env.txt"
echo "WindowServer before: $w0"; echo "WindowServer after:  $w1"
guard=0
[ "$w0" = "$w1" ] || { echo "GUARD FAIL: WINDOWSERVER CHANGED"; guard=1; }
for n in $FAULTS; do
  a=$(echo "$c0" | tr ' ' '\n' | sed -n "s/^$n=//p"); b=$(echo "$c1" | tr ' ' '\n' | sed -n "s/^$n=//p")
  [ "$a" = "$b" ] || { echo "GUARD FAIL: $n rose $a -> $b"; guard=1; }
done
[ $guard = 1 ] && { echo "guard 10" >> "$D/env.txt"; exit 10; }
echo "guard clean"
exit $rc_all
