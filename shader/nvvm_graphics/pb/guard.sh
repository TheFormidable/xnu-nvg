# Sourced by pb-*-run.sh, ulp-gpu-run.sh and tools/cuinit/rt-probe-run.sh: WindowServer's PID and start time and the kernel
# log's Xid and assert lines of XnuNvgRM (kernel/k1/k1-run.sh's predicate) before and after; any change is exit 10.
# guard_begin <env.txt>, guard_end <env.txt>.
k1_faults() {
  log show --last boot --style compact --predicate \
    'eventMessage CONTAINS "XnuNvgRM" OR eventMessage CONTAINS "NVRM:" OR eventMessage CONTAINS "XnuNvgRMT" OR eventMessage CONTAINS "xnvg"' \
    2>/dev/null | grep -cE 'Xid|assert'
}
counters() { printf 'k1_xid_assert_lines=%s ' "$(k1_faults)"; }
ws() { pid=$(pgrep -x WindowServer | head -1); echo "$pid $(ps -o lstart= -p "$pid" 2>/dev/null)"; }
guard_begin() { w0=$(ws); c0=$(counters); { echo "windowserver before: $w0"; echo "counters before: $c0"; } >> "$1"; }
guard_end() {  # returns 10 when the guard failed
  local w1 c1 g=0
  w1=$(ws); c1=$(counters)
  { echo "windowserver after: $w1"; echo "counters after: $c1"; } >> "$1"
  echo "WindowServer before: $w0"; echo "WindowServer after:  $w1"
  [ "$w0" = "$w1" ] || { echo "GUARD FAIL: WINDOWSERVER CHANGED"; g=1; }
  [ "$c0" = "$c1" ] || { echo "GUARD FAIL: $c0-> $c1"; g=1; }
  [ $g = 1 ] && { echo "guard 10" >> "$1"; return 10; }
  echo "guard clean"; return 0
}
