#!/bin/bash
# metal/shader/ws_gpu/ws_gpu.sh [pipelines|run]: WindowServer's 258 shader functions (24H241) on the GPU of this K1, through the
# installed NVGMetal (or NVG_MT_BUNDLE). No sudo, no kexts, no reboot, does not touch WindowServer. Builds ws_gpu, runs every job
# of jobs.tsv (from ws_gpu_jobs.py), restarts after a command buffer that fails or a crash, counts Xid during the run.
# Output: k1-results/ws-gpu-<date>/ (out.tsv one line per job, resumen.txt per function, xid.txt).
set -u
H=$(cd "$(dirname "$0")" && pwd); X=$(cd "$H/../../.." && pwd); MODE=${1:-run}
D=$X/k1-results/ws-gpu-$MODE-$(date +%Y%m%d-%H%M%S); mkdir -p "$D" || exit 2
clang -fobjc-arc -O1 -Wall -framework Metal -framework Foundation -framework IOKit "$H/ws_gpu.m" -o "$D/ws_gpu" || exit 2
S=/System/Library; QC=$S/Frameworks/QuartzCore.framework/Versions/A/Resources/default.metallib
SL=$S/PrivateFrameworks/SkyLight.framework/Versions/A/Resources/SkyLightShaders.air64.metallib
CI=$S/Frameworks/CoreImage.framework/Versions/A/Resources/default.metallib
ws0=$(pgrep -x WindowServer | head -1); t0=$(date '+%Y-%m-%d %H:%M:%S')
# run mode executes only the first variant and state of each function (WS_GPU_RUN_ALL=1: all); the rest builds the pipeline only.
# A command buffer over 2 s (a hang: the driver resets the channel with Xid 109) ends the process (exit 5); the run goes on at
# the next job, and stops for good after MAXHANG hangs (default 6).
MAXHANG=${MAXHANG:-6}; hangs=0
# WS_GPU_DUMP=1: pixel oracle, outputs of each job to $D/dump (compare two runs with tools/ws_gpu_diff.py A/dump B/dump).
[ "${WS_GPU_DUMP:-}" = 1 ] && { mkdir -p "$D/dump"; export WS_GPU_DUMP="$D/dump"; }
first=${WS_GPU_FIRST:-0}; total=$(wc -l < "$H/jobs.tsv"); tries=0
while [ "$first" -lt "$total" ] && [ "$tries" -lt 200 ]; do
  perl -e 'alarm 1800; exec @ARGV' "$D/ws_gpu" "$H/jobs.tsv" "$D/out.tsv" "$MODE" "$first" QuartzCore="$QC" SkyLight="$SL" CoreImage="$CI" 2>> "$D/stderr.log"
  rc=$?; last=$(tail -1 "$D/out.tsv" 2>/dev/null | cut -f1); [ -n "$last" ] || last=$((first-1))
  [ $rc -eq 0 ] && break
  if [ $rc -eq 5 ]; then hangs=$((hangs+1)); sleep 3
    [ $hangs -ge $MAXHANG ] && { echo "PARADA: $hangs cuelgues; WS_GPU_FIRST=$((last+1)) para seguir" | tee -a "$D/restarts.txt"; break; }; fi
  echo "rc=$rc after job $last" >> "$D/restarts.txt"
  if [ $rc -ne 3 ]; then printf '%s\tCRASH\t-\t-\t-\tPIPE -\tRUN -\tws_gpu ended with %s after this job\n' "$((last+1))" "$rc" >> "$D/out.tsv"; last=$((last+1)); fi
  first=$((last+1)); tries=$((tries+1))
done
log show --start "$t0" --predicate 'eventMessage CONTAINS "Xid"' --style compact 2>/dev/null | grep -v ' log\[' > "$D/xid.txt"
ws1=$(pgrep -x WindowServer | head -1)
awk -F'\t' '$2!="CRASH"{k=$3"\t"$4; n[k]++; if($6!="PIPE OK") pf[k]++; if($7=="RUN OK") ro[k]++; if($7=="RUN FAIL") rf[k]++; if($7=="RUN SKIP") rs[k]++}
  END{for(k in n) printf "%s\t%d\tpipeFAIL=%d\trunOK=%d\trunFAIL=%d\trunSKIP=%d\n",k,n[k],pf[k],ro[k],rf[k],rs[k]}' "$D/out.tsv" | sort > "$D/resumen.txt"
{ echo "funciones: $(wc -l < "$D/resumen.txt")"; awk -F'\t' '{split($4,a,"=");split($5,b,"=");split($6,c,"=");
  if(a[2]==0&&b[2]>0&&c[2]==0)ok++; else if(c[2]>0)rf++; else if(a[2]>0&&b[2]==0)np++; else sk++} END{print "run OK sin fallos:",ok+0," con fallo de ejecución:",rf+0," sin pipeline:",np+0," otros/skip:",sk+0}' "$D/resumen.txt"
  echo "Xid durante la prueba: $(grep -c 'Xid' "$D/xid.txt")"; echo "WindowServer $ws0 -> $ws1"; echo "reinicios del arnés: $tries"; } | tee "$D/veredicto.txt"
echo "$D"
