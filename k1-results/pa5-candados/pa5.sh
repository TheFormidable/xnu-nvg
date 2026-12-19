#!/bin/bash
# PA5: tanda Metal probes on this worktree's NVGMetal.bundle, and the multithreaded benches on the installed bundle with
# this worktree's runtime (NVG_RUNTIME_LIB), collecting NVG_LOCK_WAIT
cd ~/xnu-nvg-work/cuda; R=k1-results/pa5-candados; mkdir -p $R
export NVGMETAL_BUNDLE=$PWD/build/pa5/NVGMetal.bundle NVG_TANDA_PROBES=$PWD/build/pa5
xid() { ioreg -r -c XnuNvgRM -d 1 -w0 | grep -o '"count"=[0-9]*,"last"=[0-9]*' | head -1; }
ws() { pgrep -x WindowServer >/dev/null || { echo "WS DOWN"; exit 3; }; }
t() { local n=$1; shift; local a=$(date +%s); "$@" < /dev/null > $R/$n.txt 2>&1; echo "$n rc=$? secs=$(( $(date +%s)-a )) xid $(xid)"; ws; }
echo "xid antes $(xid)"
t 50 tools/tanda/50-mtl-sondas.sh $R/50
t 46 tools/tanda/46-mtl-rechazos.sh $R/46
export NVG_RUNTIME_LIB=$PWD/build/libnvg_vulkan.dylib; unset NVGMETAL_BUNDLE NVG_TANDA_PROBES
to() { perl -e 'alarm shift; exec @ARGV' "$@"; }
t bench_pipelines to 300 build/pa5-med/bench_pipelines 32 16
t bench_eventos to 300 build/pa5-med/bench_eventos 2000
