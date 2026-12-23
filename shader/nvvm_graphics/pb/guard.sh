# Sourced by pb-run.sh and pb-inject-run.sh: the guard of tools/cuinit/rt-probe-run.sh (WindowServer PID and start time, 30
# NVRM/NVAccel fault counters before and after; any change is exit 10). guard_begin <env.txt>, guard_end <env.txt>.
FAULTS="nvrm_xid_count nvrm_chan_recovered nvrm_chan_gave_up nvrm_chan_dropped nvrm_bugchecks nvrm_rm_asserts
 nvrm_rc_refused nvrm_rc_wait_timeouts nvrm_nano_leaked nvrm_nano_bad_handle nvrm_dma_fail nvrm_dma_leaked nvrm_kmap_nomem
 nvrm_bh_stuck nvrm_wq_abandoned nvrm_wq_enq_fail nvrm_evt_post_drain_stuck nvrm_isr_skipped nvrm_fence_wait_dead
 nvrm_fence_wait_timeout nvrm_fence_wait_aborted nvrm_fence_expired_gpu nvrm_fence_end_chan_err nvrm_fence_map_fail
 nvaccel_surface_fence_dead nvaccel_surface_fence_timeouts nvaccel_surface_fence_errors nvaccel_iop_fail
 nvaccel_vm_refused nvrmfb_flip_latch_timeouts"
# K1 (our own kernel driver XnuNvgRM owns the GPU, the reference driver's NVRM is absent): the reference driver's counters read "absent", so the
# guard counts the kernel log's Xid and assert lines of XnuNvgRM instead (kernel/k1/k1-run.sh's predicate)
K1=0; [ "$(ioreg -r -c XnuNvgRM -d 1 2>/dev/null | grep -c '+-o')" -gt 0 ] && [ "$(ioreg -r -c NVRM -d 1 2>/dev/null | grep -c '+-o')" = 0 ] && K1=1
k1_faults() {
  log show --last boot --style compact --predicate \
    'eventMessage CONTAINS "XnuNvgRM" OR eventMessage CONTAINS "NVRM:" OR eventMessage CONTAINS "XnuNvgRMT" OR eventMessage CONTAINS "xnvg"' \
    2>/dev/null | grep -cE 'Xid|assert'
}
counters() {
  if [ $K1 = 1 ]; then printf 'k1_xid_assert_lines=%s ' "$(k1_faults)"; return; fi
  for n in $FAULTS; do printf '%s=%s ' "$n" "$(sysctl -n debug.$n 2>/dev/null || echo absent)"; done
}
ws() { pid=$(pgrep -x WindowServer | head -1); echo "$pid $(ps -o lstart= -p "$pid" 2>/dev/null)"; }
guard_begin() { w0=$(ws); c0=$(counters); { echo "boot: $([ $K1 = 1 ] && echo K1 XnuNvgRM || echo normal)"; echo "windowserver before: $w0"; echo "counters before: $c0"; } >> "$1"; }
guard_end() {  # returns 10 when the guard failed
  local w1 c1 a b n g=0
  w1=$(ws); c1=$(counters)
  { echo "windowserver after: $w1"; echo "counters after: $c1"; } >> "$1"
  echo "WindowServer before: $w0"; echo "WindowServer after:  $w1"
  [ "$w0" = "$w1" ] || { echo "GUARD FAIL: WINDOWSERVER CHANGED"; g=1; }
  local names=$FAULTS; [ $K1 = 1 ] && names=k1_xid_assert_lines
  for n in $names; do
    a=$(echo "$c0" | tr ' ' '\n' | sed -n "s/^$n=//p"); b=$(echo "$c1" | tr ' ' '\n' | sed -n "s/^$n=//p")
    [ "$a" = "$b" ] || { echo "GUARD FAIL: $n rose $a -> $b"; g=1; }
  done
  [ $g = 1 ] && { echo "guard 10" >> "$1"; return 10; }
  echo "guard clean"; return 0
}
