#!/bin/bash
# tools/k1_air2nvvm_gpu.sh: AIR->NVVM's GPU round from a worktree, without installing anything (no sudo, no kexts, no
# reboot). Builds libair2nvvm and an NVGMetal.bundle from THIS checkout (runtime and Vulkan headers from ~/xnu-nvg, or
# NVG_RUNTIME_X), compiles the RT probe's shader with Apple's Metal toolchain and runs metal/frontal/tools/nvgmetal_rt
# with NVGMETAL_RAYTRACING=1 (sections sizes/build/compact/refit/copy/refusals and phase 2 "trace": a kernel's intersect()
# translated by air2nvvm into NVIDIA's ray query). Counts Xid during the run.
# Output: k1-results/air2nvvm-gpu-<date>/ (build logs, rt.log, xid.txt, veredicto.txt). Last line: the folder.
set -u
X=$(cd "$(dirname "$0")/.." && pwd); M=${NVG_RUNTIME_X:-$HOME/xnu-nvg}
D=$X/k1-results/air2nvvm-gpu-$(date +%Y%m%d-%H%M%S); mkdir -p "$D" "$X/build" || exit 2
[ -f "$M/build/libnvg_vulkan.dylib" ] || { echo "no runtime in $M/build"; exit 2; }
[ "$X" = "$M" ] || ln -sf "$M/build/libnvg_vulkan.dylib" "$X/build/libnvg_vulkan.dylib"
echo "== libair2nvvm"; "$X/research/nvvm_graphics/air2nvvm/build_macos.sh" > "$D/build-air2nvvm.log" 2>&1 || { tail -5 "$D/build-air2nvvm.log"; exit 3; }
echo "== NVGMetal.bundle"
NVG_VULKAN_INCLUDE=${NVG_VULKAN_INCLUDE:-$M/vendor-local/Vulkan-Headers/include} "$X/metal/frontal/build_macos.sh" "$D/out" > "$D/build-bundle.log" 2>&1 || { tail -5 "$D/build-bundle.log"; exit 3; }
echo "== probe"
T=$X/metal/frontal/tools
xcrun -sdk macosx metal -std=metal3.1 -c "$T/nvgmetal_rt.metal" -o "$D/rt.air" && xcrun -sdk macosx metallib "$D/rt.air" -o "$D/rt.metallib" || exit 3
clang -fobjc-arc -O1 -framework Metal -framework Foundation -framework IOKit "$T/nvgmetal_rt.m" -o "$D/nvgmetal_rt" || exit 3
t0=$(date '+%Y-%m-%d %H:%M:%S'); ws0=$(pgrep -x WindowServer | head -1)
mkdir -p "$D/s3"; NVG_S3_DUMP_ALL="$D/s3" NVGMETAL_RAYTRACING=1 perl -e 'alarm 120; exec @ARGV' "$D/nvgmetal_rt" "$D/out/NVGMetal.bundle" "$D/rt.metallib" > "$D/rt.log" 2>&1; rc=$?
log show --start "$t0" --predicate 'eventMessage CONTAINS "Xid"' --style compact 2>/dev/null | grep -v ' log\[' > "$D/xid.txt"
{ grep -E '^(section|trace:|FAIL|NVGMETAL_RT)' "$D/rt.log"; echo "rc=$rc  Xid: $(grep -c Xid "$D/xid.txt")  WindowServer $ws0 -> $(pgrep -x WindowServer | head -1)"; } | tee "$D/veredicto.txt"
echo "$D"
# --rq: also the driver's own compile of a ray query (pb51) to diff the state words in the cloud
if [ "${1:-}" = --rq ]; then
  T=pb51-$(date +%H%M%S); "$X/research/nvvm_graphics/pb/pb-oracle-run.sh" "$T" 60 --rq | tail -4
  tar czf "$D/diag.tgz" -C "$D" s3 rt.log -C "$X/research/nvvm_graphics/pb/runs" "$T" && echo "diag: $D/diag.tgz"
fi
