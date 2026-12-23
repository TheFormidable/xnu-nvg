#!/bin/bash
# tools/cuinit/par.sh PROBE ICD : NVG_RT_PROBE_WRAP for tools/cuinit/rt-probe-run.sh (concurrency, Isaac 2026-12-04). Runs NVG_PAR
# (2..4, default 2) copies of the probe at the same time, each with its own NGX app directory (NVG_NGX_APP_DIR.N),
# under the one guard of rt-probe-run.sh (WindowServer and 30 NVRM counters before/after the whole set). Each copy's
# output goes to par.N.log in the run directory and is echoed with a "[N] " prefix; the exit status is the largest.
set -u
X=$(cd "$(dirname "$0")/../.." && pwd)
T=${NVG_PAR_SECONDS:-100}   # each copy has its own hard limit, below rt-probe-run.sh's, so none outlives the guard
N=${NVG_PAR:-2}; case $N in 2|3|4) ;; *) echo "par.sh: NVG_PAR must be 2..4"; exit 2;; esac
pids=()
for i in $(seq 1 "$N"); do
  app=${NVG_NGX_APP_DIR:-}; [ -n "$app" ] && { app="$app.$i"; mkdir -p "$app"; }
  NVG_NGX_APP_DIR=$app "$X/tools/run_to.sh" "$T" "$@" > "par.$i.log" 2>&1 &
  pids+=($!)
done
rc=0; i=0
for p in "${pids[@]}"; do i=$((i+1)); wait "$p"; r=$?; echo "PAR copy $i pid $p rc=$r"; [ $r -gt $rc ] && rc=$r; done
for i in $(seq 1 "$N"); do sed "s/^/[$i] /" "par.$i.log"; done
exit $rc
