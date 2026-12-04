# Sourced by pb-run.sh and pb-inject-run.sh: the guard of s146/rt-probe-run.sh (WindowServer PID and start time, 30
# NVRM/NVAccel fault counters before and after; any change is exit 10). guard_begin <env.txt>, guard_end <env.txt>.
FAULTS="nvrm_xid_count nvrm_chan_recovered nvrm_chan_gave_up nvrm_chan_dropped nvrm_bugchecks nvrm_rm_asserts
 nvrm_rc_refused nvrm_rc_wait_timeouts nvrm_nano_leaked nvrm_nano_bad_handle nvrm_dma_fail nvrm_dma_leaked nvrm_kmap_nomem
 nvrm_bh_stuck nvrm_wq_abandoned nvrm_wq_enq_fail nvrm_evt_post_drain_stuck nvrm_isr_skipped nvrm_fence_wait_dead
 nvrm_fence_wait_timeout nvrm_fence_wait_aborted nvrm_fence_expired_gpu nvrm_fence_end_chan_err nvrm_fence_map_fail
 nvaccel_surface_fence_dead nvaccel_surface_fence_timeouts nvaccel_surface_fence_errors nvaccel_iop_fail
 nvaccel_vm_refused nvrmfb_flip_latch_timeouts"
counters() { for n in $FAULTS; do printf '%s=%s ' "$n" "$(sysctl -n debug.$n 2>/dev/null || echo absent)"; done; }
ws() { pid=$(pgrep -x WindowServer | head -1); echo "$pid $(ps -o lstart= -p "$pid" 2>/dev/null)"; }
guard_begin() { w0=$(ws); c0=$(counters); { echo "windowserver before: $w0"; echo "counters before: $c0"; } >> "$1"; }
guard_end() {  # returns 10 when the guard failed
  local w1 c1 a b n g=0
  w1=$(ws); c1=$(counters)
  { echo "windowserver after: $w1"; echo "counters after: $c1"; } >> "$1"
  echo "WindowServer before: $w0"; echo "WindowServer after:  $w1"
  [ "$w0" = "$w1" ] || { echo "GUARD FAIL: WINDOWSERVER CHANGED"; g=1; }
  for n in $FAULTS; do
    a=$(echo "$c0" | tr ' ' '\n' | sed -n "s/^$n=//p"); b=$(echo "$c1" | tr ' ' '\n' | sed -n "s/^$n=//p")
    [ "$a" = "$b" ] || { echo "GUARD FAIL: $n rose $a -> $b"; g=1; }
  done
  [ $g = 1 ] && { echo "guard 10" >> "$1"; return 10; }
  echo "guard clean"; return 0
}
