#!/bin/bash
# Superar el Metal sobre reinicio13: capacidades, bench_pipelines, MetalTest 4 pruebas, Xid y WindowServer.
set -u
D=${1:?dir}; mkdir -p "$D"; B=$HOME/xnu-nvg-work/medicion/bin; M=$HOME/xnu-nvg-work/k1/metaltest-src
ws0=$(pgrep -x WindowServer | head -1); echo "WindowServer inicio $ws0" > "$D/windowserver.txt"
uname -v > "$D/arranque.txt"; sysctl -n kern.bootargs >> "$D/arranque.txt"; sysctl -n kern.boottime >> "$D/arranque.txt"
"$B/caps13" > "$D/1-capacidades.txt" 2>&1; echo "caps rc=$?"
"$B/bench_pipelines" 32 16 > "$D/2a-bench_paralelo-1.txt" 2>&1; echo "bench1 rc=$?"
"$B/bench_pipelines" 32 16 > "$D/2b-bench_paralelo-2.txt" 2>&1; echo "bench2 rc=$?"
NVG_COMPILE_PARALLEL=0 "$B/bench_pipelines" 32 16 > "$D/2c-bench_serie.txt" 2>&1; echo "bench3 rc=$?"
( cd "$M" && perl -e 'alarm 300; exec @ARGV' ./build/MetalTest --libs "$M/build" --tests-only --driver-log --output "$D/3-metaltest.json" --only mesh_shader,argument_buffer_texture_sampler,visible_function_table,raster_icb ) > "$D/3-metaltest.log" 2>&1; echo "metaltest rc=$?" | tee "$D/3-metaltest.rc"
/usr/bin/log show --last 15m --style compact --predicate 'eventMessage CONTAINS "NVRM: Xid" AND process != "log"' > "$D/4-xid-15m.txt" 2>&1
ws1=$(pgrep -x WindowServer | head -1); echo "WindowServer final $ws1" >> "$D/windowserver.txt"
