#!/bin/bash
# tools/tanda/35-acc-perf.sh OUT: why PerformanceStatistics has (or lacks) "Device Utilization %": NVGA's own diagnosis in nvga-perf
# (utilization = ok | rm-error | no-sample | same-stamp | ..., with the RM status and the read counts) and this boot's NVGA perf
# log. Read only: no sudo, no windows, < 1 min. Line: CHECK ... ACC "PerformanceStatistics y ritmo de telemetría".
set -u
O=${1:?carpeta de resultados}; mkdir -p "$O" || exit 2
lim() { perl -e 'alarm shift; exec @ARGV' "$@"; }
A=$(lim 20 ioreg -rxw0 -c NVGAccelerator -d1 2>/dev/null)
printf '%s\n' "$A" | grep -E '"nvga-perf"|"PerformanceStatistics"' > "$O/acc-perf-diag.txt"
lim 60 log show --last boot --style compact --predicate 'eventMessage CONTAINS "NVGA: perf"' 2>/dev/null | grep -v '^Timestamp' | head -60 > "$O/acc-perf-log.txt"
p=$(printf '%s\n' "$A" | grep '"nvga-perf"' | head -1)
f() { printf '%s\n' "$p" | sed -n "s/.*\"$1\"=\"*\([^,\"}]*\).*/\1/p" | head -1; }
why=$(f utilization); st=$(f utilization-rm-status); rd=$(f utilization-reads); n=$(f utilization-samples-averaged)
has=$(printf '%s\n' "$A" | grep '"PerformanceStatistics"' | grep -c 'Device Utilization %')
d="nvga-perf: utilization=${why:-?} rm-status=${st:-?} reads=${rd:-?} samples=${n:-?}; log: $(head -2 "$O/acc-perf-log.txt" | cut -c1-120 | tr '\n' ' ')"
if [ "$has" -gt 0 ]; then echo "CHECK PASS ACC PerformanceStatistics y ritmo de telemetría — Device Utilization % publicado; $d"
else echo "CHECK FAIL ACC PerformanceStatistics y ritmo de telemetría — sin Device Utilization %; $d"; fi
