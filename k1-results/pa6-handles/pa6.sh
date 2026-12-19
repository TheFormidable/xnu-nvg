#!/bin/bash
# PA6: the tanda's Metal probes against this worktree's NVGMetal.bundle (its libnvg_vulkan is build/libnvg_vulkan.dylib)
cd ~/xnu-nvg-work/cuda; R=k1-results/pa6-handles; mkdir -p $R
export NVGMETAL_BUNDLE=$PWD/build/pa6/NVGMetal.bundle NVG_TANDA_PROBES=$PWD/build/pa6
xid() { ioreg -r -c XnuNvgRM -d 1 -w0 | grep -o '"count"=[0-9]*,"last"=[0-9]*' | head -1; }
echo "xid antes $(xid)"
tools/tanda/46-mtl-rechazos.sh $R/46 < /dev/null > $R/46.txt 2>&1; echo "46 rc=$? xid $(xid)"
pgrep -x WindowServer >/dev/null || { echo "WS DOWN"; exit 3; }
tools/tanda/50-mtl-sondas.sh $R/50 < /dev/null > $R/50.txt 2>&1; echo "50 rc=$? xid $(xid)"
pgrep -x WindowServer >/dev/null || echo "WS DOWN"
