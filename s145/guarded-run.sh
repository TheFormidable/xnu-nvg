#!/bin/bash
# s145/guarded-run.sh TAG SECONDS COMMAND [ARGS...]
#
# Stage 145: the same machine guard as metaltest-run.sh around any GPU probe (test_import_fd, test_nvg_ngi, ...):
# WindowServer's PID and start time and NVRM's fault counters before and after, plugin-independent. A changed
# WindowServer or a risen counter is a failed run (exit 10) whatever the probe says. Output in s145/runs/TAG/.
set -u
X=$(cd "$(dirname "$0")/.." && pwd)
T=${1:?tag}; S=${2:?seconds}; shift 2
D=$X/s145/runs/$T
[ -e "$D" ] && { echo "guarded-run.sh: $D exists"; exit 2; }
mkdir -p "$D" || exit 2
FAULTS="nvrm_xid_count nvrm_chan_recovered nvrm_chan_gave_up nvrm_chan_dropped nvrm_bugchecks nvrm_rm_asserts
 nvrm_rc_refused nvrm_rc_wait_timeouts nvrm_nano_leaked nvrm_nano_bad_handle nvrm_dma_fail nvrm_dma_leaked nvrm_kmap_nomem
 nvrm_bh_stuck nvrm_wq_abandoned nvrm_wq_enq_fail nvrm_evt_post_drain_stuck nvrm_isr_skipped nvrm_fence_wait_dead
 nvrm_fence_wait_timeout nvrm_fence_wait_aborted nvrm_fence_expired_gpu nvrm_fence_end_chan_err nvrm_fence_map_fail
 nvaccel_surface_fence_dead nvaccel_surface_fence_timeouts nvaccel_surface_fence_errors nvaccel_iop_fail
 nvaccel_vm_refused nvrmfb_flip_latch_timeouts"
GAUGES="nvrm_kmap_live nvrm_dma_live_bytes nvrmfb_vram_mapped_bytes nvrm_fence_live nvaccel_res_new nvaccel_res_free"
counters() { for n in $FAULTS; do printf '%s=%s ' "$n" "$(sysctl -n debug.$n 2>/dev/null || echo absent)"; done; }
gauges() { for n in $GAUGES; do printf '%s=%s ' "$n" "$(sysctl -n debug.$n 2>/dev/null || echo absent)"; done; }
ws() { pid=$(pgrep -x WindowServer | head -1); echo "$pid $(ps -o lstart= -p "$pid" 2>/dev/null)"; }
w0=$(ws); c0=$(counters); g0=$(gauges)
{ echo "command $*"; [ -f "$1" ] && echo "binary $(shasum -a256 "$1" | cut -c1-64)"
  echo "icd $(shasum -a256 "$X/build/libnvg_vulkan.dylib" | cut -c1-64)"
  echo "windowserver before: $w0"; echo "counters before: $c0"; echo "gauges before: $g0"; } > "$D/env.txt"
"$X/s145/run_to.sh" "$S" "$@" > "$D/run.log" 2>&1
rc=$?
w1=$(ws); c1=$(counters); g1=$(gauges)
{ echo "rc $rc"; echo "windowserver after: $w1"; echo "counters after: $c1"; echo "gauges after: $g1"; } >> "$D/env.txt"
echo "rc=$rc"; echo "WindowServer before: $w0"; echo "WindowServer after:  $w1"
guard=0
[ "$w0" = "$w1" ] || { echo "GUARD FAIL: WINDOWSERVER CHANGED"; guard=1; }
for n in $FAULTS; do
  a=$(echo "$c0" | tr ' ' '\n' | sed -n "s/^$n=//p"); b=$(echo "$c1" | tr ' ' '\n' | sed -n "s/^$n=//p")
  [ "$a" = "$b" ] || { echo "GUARD FAIL: $n rose $a -> $b"; guard=1; }
done
[ $guard = 1 ] && { echo "guard 10" >> "$D/env.txt"; exit 10; }
echo "guard clean"
exit $rc
