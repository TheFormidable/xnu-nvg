#!/bin/bash
# s145/baseline-run.sh TAG SECONDS [MetalTest args...]
#
# The comparison baseline: the same MetalTest binary and arguments on the driver installed on this Mac (NVMTL on NVK),
# with no plugin injected and no backend variable. WindowServer's PID/start time and NVRM's fault counters are recorded
# before and after, as in metaltest-run.sh. Results: s145/runs/TAG/{report.json,run.log,env.txt}.
set -u
X=$(cd "$(dirname "$0")/.." && pwd)
T=${1:?tag}; S=${2:?seconds}; shift 2
D=$X/s145/runs/$T
[ -e "$D" ] && { echo "baseline-run.sh: $D exists"; exit 2; }
MT=${METALTEST:-$HOME/nvg-metal/metaltest/build}
mkdir -p "$D/tmp" || exit 2
counters() { for n in debug.nvrm_xid_count debug.nvrm_chan_recovered debug.nvrm_chan_gave_up debug.nvrm_chan_dropped; do printf '%s=%s ' "${n#debug.}" "$(sysctl -n $n)"; done; }
ws() { pid=$(pgrep -x WindowServer | head -1); echo "$pid $(ps -o lstart= -p "$pid" 2>/dev/null)"; }
w0=$(ws); c0=$(counters)
{ echo "baseline: installed driver (NVMTL over NVK), no --nvmtl-plugin, no NVMTL_BACKEND"
  echo "metaltest $(shasum -a256 "$MT/MetalTest" | cut -c1-64)"; echo "args $*"; echo "windowserver before: $w0"; echo "counters before: $c0"; } > "$D/env.txt"
cd "$D" || exit 2
env -u NVMTL_BACKEND -u NVMTL_BACKEND_STRICT -u NVMTL_ICD_LIB TMPDIR="$D/tmp" \
  "$X/s145/run_to.sh" "$S" "$MT/MetalTest" --libs "$MT" --output "$D/report.json" --driver-log "$@" > "$D/run.log" 2>&1
rc=$?
w1=$(ws); c1=$(counters)
{ echo "rc $rc"; echo "windowserver after: $w1"; echo "counters after: $c1"; } >> "$D/env.txt"
echo "rc=$rc"; echo "WindowServer before: $w0"; echo "WindowServer after:  $w1"; echo "counters before: $c0"; echo "counters after:  $c1"
[ "$w0" = "$w1" ] || echo "WINDOWSERVER CHANGED"
[ "$c0" = "$c1" ] || echo "COUNTER ROSE"
tail -n 3 "$D/run.log"
exit $rc
