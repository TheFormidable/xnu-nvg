#!/bin/bash
M=$HOME/xnu-nvg-work/k1/metaltest-src; O=$HOME/xnu-nvg-work/m37
ws0=$(pgrep -x WindowServer|head -1); echo "WS0 $ws0"
run(){ n=$1; only=$2; shift 2
 ( cd "$M" && env "$@" perl -e 'alarm 300; exec @ARGV' ./build/MetalTest --libs build --tests-only --driver-log --output "$O/$n.json" --only "$only" ) > "$O/$n.log" 2>&1
 echo "$n rc=$?"; grep -E '^(PASS|FAIL|SKIP) ' "$O/$n.log" | cut -c1-200; }
run ab argument_buffer_texture_sampler X=1
run vft visible_function_table X=1
run icb raster_icb X=1
run mesh mesh_shader NVG_MESH=1
echo "WS1 $(pgrep -x WindowServer|head -1)"
