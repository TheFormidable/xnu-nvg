#!/bin/bash
# PA5 paso 1: tanda Metal probes on this worktree's bundle, benches and nvg-gpu with this worktree's runtime; NVG_LOCK_WAIT
cd ~/xnu-nvg-work/cuda; R=k1-results/pa5-sin-candado; mkdir -p $R
export NVGMETAL_BUNDLE=$PWD/build/pa5b/NVGMetal.bundle NVG_TANDA_PROBES=$PWD/build/pa5b
xid() { ioreg -r -c XnuNvgRM -d 1 -w0 | grep -o '"count"=[0-9]*,"last"=[0-9]*' | head -1; }
ws() { pgrep -x WindowServer >/dev/null || { echo "WS DOWN"; exit 3; }; }
t() { local n=$1; shift; local a=$(date +%s); "$@" < /dev/null > $R/$n.txt 2>&1; echo "$n rc=$? secs=$(( $(date +%s)-a )) xid $(xid)"; ws; }
to() { perl -e 'alarm shift; exec @ARGV' "$@"; }
echo "xid antes $(xid)"
t 50 tools/tanda/50-mtl-sondas.sh $R/50
t 46 tools/tanda/46-mtl-rechazos.sh $R/46
export NVG_RUNTIME_LIB=$PWD/build/libnvg_vulkan.dylib; unset NVGMETAL_BUNDLE NVG_TANDA_PROBES
t bench_pipelines to 300 build/pa5b-med/bench_pipelines 32 16
t bench_eventos to 300 build/pa5b-med/bench_eventos 2000
t nvg-gpu to 60 build/pa5b-med/nvg-gpu
