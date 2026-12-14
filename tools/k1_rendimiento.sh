#!/bin/bash
# tools/k1_rendimiento.sh: the GPU checks of the performance-against-Linux plan that the cloud cannot make, in one go, on a K1
# with this branch's NVGMetal installed. No sudo, no kexts, no reboot, does not touch WindowServer.
#  1. framebuffer fetch without copies (NVG_FETCH_LOCAL=1: feedback loop + VK_KHR_dynamic_rendering_local_read, nvg_render.c):
#     WindowServer's 258 functions on the GPU (ws_gpu run) with it, then MetalTest whole with it; both must match the default run
#     (same RUN OK, 0 Xid) and NVGMetal's log must say "framebuffer fetch without copies".
#  2. the driver's own paging (NVG_PAGEABLE=1): MetalTest whole with it; the log keeps NVG_HEAP32_*_REFUSED if the VA the driver
#     reserves for it is refused (docs/ADAPTADORES.md).
# Output: k1-results/rendimiento-<date>/summary.txt (and the runs' own folders).
set -u
X=$(cd "$(dirname "$0")/.." && pwd)
M=${METALTEST:-$HOME/xnu-nvg-work/k1/metaltest-src}
sysctl -n kern.bootargs | grep -q 'xnvg=1' || { echo "k1_rendimiento.sh: this is not a K1 boot"; exit 2; }
D=$X/k1-results/rendimiento-$(date +%Y%m%d-%H%M%S); mkdir -p "$D" || exit 2
S=$D/summary.txt
xid() { log show --start "$1" --predicate 'process != "log" AND eventMessage CONTAINS "NVRM: Xid"' 2>/dev/null | grep -c "Xid" ; }
mt() { # name, env...
  n=$1; shift
  [ -x "$M/build/MetalTest" ] || { echo "$n: no MetalTest in $M/build" >> "$S"; return; }
  t=$(date '+%Y-%m-%d %H:%M:%S')
  # MetalFX aborts the whole process (K1 diario 13-dic: rc=134 after 19 PASS), as k1_todo.sh leaves it out
  only=$("$M/build/MetalTest" --list-tests 2>/dev/null | awk '$1=="tests" && $2 !~ /metalfx/{print $2}' | tr '\n' ',' | sed 's/,$//')
  ( cd "$M" && env "$@" perl -e 'alarm 900; exec @ARGV' ./build/MetalTest --libs "$M/build" --tests-only --driver-log --only "$only" --output "$D/$n.json" ) > "$D/$n.log" 2>&1
  echo "$n rc=$? PASS $(grep -c '^PASS ' "$D/$n.log") FAIL $(grep -c '^FAIL ' "$D/$n.log") Xid $(xid "$t")" >> "$S"
  grep '^FAIL ' "$D/$n.log" | cut -c1-160 >> "$S"
  grep -h "framebuffer fetch\|NVG_HEAP32_" "$D/$n.log" | sort | uniq -c | head -5 >> "$S"
}
ws() { # name, env...
  n=$1; shift
  t=$(date '+%Y-%m-%d %H:%M:%S')
  env "$@" bash "$X/metal/shader/ws_gpu/ws_gpu.sh" run > "$D/ws-$n.txt" 2>&1
  o=$(ls -dt "$X"/k1-results/ws-gpu-run-* | head -1)
  echo "ws_gpu $n: $(cut -f7 "$o/out.tsv" | sort | uniq -c | tr '\n' ' ') Xid $(xid "$t") ($o)" >> "$S"
  grep -h "framebuffer fetch" "$o/stderr.log" 2>/dev/null | sort | uniq -c | head -3 >> "$S"
}
echo "K1 rendimiento $(date)  $(git -C "$X" log --oneline -1)" > "$S"
ws base
ws fetchlocal NVG_FETCH_LOCAL=1
mt base
mt fetchlocal NVG_FETCH_LOCAL=1
mt pageable NVG_PAGEABLE=1
cat "$S"; echo "$D"
