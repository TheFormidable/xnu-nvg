#!/bin/bash
# s145/sparse-probe-run.sh TAG [SECONDS] [PHASES] : sparse resources probe (metal/docs/11-astc-sparse-tile.md)
# (build/test_sparse_probe against this checkout's build/libnvg_vulkan.dylib). Same guard as s145/metaltest-run.sh:
# WindowServer's PID and start time and 30 NVRM/NVAccel fault counters before and after; any change is exit 10
# whatever the probe says. Results: s145/runs/sparse-TAG/{probe.log,env.txt}.
# PHASES (digits 1-5, default 1234) becomes NVG_PROBE_PHASES inside the script, so the command needs no environment
# in front of it (allow rule). 1 is read only: no device, no submission. A run with phase 5 first rebuilds
# build/test_sparse_probe from this checkout (the probe only, linked with metal/core; the ICD is not rebuilt).
set -u
X=$(cd "$(dirname "$0")/.." && pwd)
T=${1:?tag}; S=${2:-120}; PH=${3:-}
case "$PH" in ''|*[!1-5]*) [ -n "$PH" ] && { echo "sparse-probe-run.sh: PHASES must be digits 1-5"; exit 2; } ;; esac
[ -n "$PH" ] && export NVG_PROBE_PHASES="$PH"
D=$X/s145/runs/sparse-$T
[ -e "$D" ] && { echo "sparse-probe-run.sh: $D exists"; exit 2; }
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
P=$X/build/test_sparse_probe; ICD=$X/build/libnvg_vulkan.dylib
case "${NVG_PROBE_PHASES:-}" in *5*)
  xcrun --sdk macosx clang -arch x86_64 -std=c11 -O2 -Wall -Wextra -Werror -Wno-missing-field-initializers \
    -I"${NVG_VULKAN_INCLUDE:-$HOME/nullmoth-claude/build2/build/gpu-src/mesa/include}" -I"$X/metal/core" \
    "$X/native/inproc/test_sparse_probe.c" "$X/metal/core/nvg_sparse.c" "$X/metal/core/nvg_rules.c" -o "$P" > "$D/build.log" 2>&1 \
    || { echo "sparse-probe-run.sh: probe build failed (see $D/build.log)"; cat "$D/build.log"; exit 2; } ;;
esac
w0=$(ws); c0=$(counters); g0=$(gauges)
{ echo "probe $(shasum -a256 "$P" | cut -c1-64)"; echo "icd $(shasum -a256 "$ICD" | cut -c1-64)"
  echo "abi $(shasum -a256 "$X/build/libnvg_abi.dylib" | cut -c1-64)"
  echo "commit $(git -C "$X" rev-parse HEAD) $(git -C "$X" status --short | wc -l | tr -d ' ') dirty"
  env | grep -E '^NVG_' | sed 's/^/env /'
  echo "windowserver before: $w0"; echo "counters before: $c0"; echo "gauges before: $g0"; } > "$D/env.txt"
cd "$D" || exit 2
"$X/s145/run_to.sh" "$S" "$P" "$ICD" > "$D/probe.log" 2>&1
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
echo "gauges before: $g0"; echo "gauges after:  $g1"
grep -E '^(SPARSE_PROBE|SPARSE_PROPS|SPARSE_REQ|FEATURES|vkCreateDevice|sparse image|bind|unbind|rebind|teardown|P3|P4|P5|  bind|  P5|NVG_WORKER_SPARSE|NVG_MAPPER|NVG_HEAP_FREE_PINNED)' "$D/probe.log" | cut -c1-400
[ $guard = 1 ] && { echo "guard 10" >> "$D/env.txt"; exit 10; }
exit $rc
