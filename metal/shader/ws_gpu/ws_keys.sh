#!/bin/bash
# metal/shader/ws_gpu/ws_keys.sh: one command on the K1 (no sudo, nothing installed, pipelines only: no GPU work, no Xid).
# Builds an NVGMetal.bundle from claude/nvga-24H241 + the S3 dumps (NVG_S3_DUMP_REFUSED, NVG_S3_DUMP_ALL) in a worktree of its own,
# then creates through that bundle (NVG_MT_BUNDLE) the pipelines of QuartzCore's fixed_* functions whose fresh keys the
# driver refused on 12-dic, with every variant: refused ones leave fresh-*, accepted ones ok-* (blob + key per stage, twin).
# Output: ~/xnu-nvg-work/ws-gpu/k1-results/ws-keys-<date>/ (out.tsv, dump/, dump.tgz).
set -u
BR=${1:-claude/s3-dump-all}
G=$HOME/xnu-nvg-work/vt-census/wt; B=$HOME/xnu-nvg-work/ws-gpu
D=$B/k1-results/ws-keys-$(date +%Y%m%d-%H%M%S); mkdir -p "$D/dump" || exit 2
W=$B/wt-s3
git -C "$G" fetch -q origin "$BR" || exit 2
rm -rf "$W"; git -C "$G" worktree prune; git -C "$G" worktree add -q --detach "$W" FETCH_HEAD || exit 2
# the runtime the video thread's bundle runs (its build/ has vendor-local/620.70.06 beside it; vt-census/wt's has not)
L=$(readlink "$HOME/xnu-nvg-work/vt-census/NVGMetal-nvdec.bundle/Contents/MacOS/libnvg_vulkan.dylib"); RB=$(dirname "${L:-$HOME/xnu-nvg/build/x}")
[ -n "$(ls -d "$RB"/../vendor-local/620.* 2>/dev/null)" ] || RB=$HOME/xnu-nvg/build
echo "runtime: $RB"
mkdir -p "$W/build"; for f in "$RB"/*; do ln -s "$f" "$W/build/"; done      # #228 lives in the bundle, the runtime is unchanged
VK=""; for c in "$HOME/xnu-nvg/vendor-local/Vulkan-Headers/include" "$G/vendor-local/Vulkan-Headers/include" "$HOME/xnu-nvg-work/vendor-local/Vulkan-Headers/include"; do
  [ -r "$c/vulkan/vulkan_core.h" ] && { VK=$c; break; }; done
[ -n "$VK" ] || VK=$(dirname "$(dirname "$(find "$HOME/xnu-nvg" "$HOME/xnu-nvg-work" -name vulkan_core.h -path '*Vulkan-Headers*' 2>/dev/null | head -1)")")
echo "Vulkan headers: $VK"
( cd "$W" && bash research/nvvm_graphics/air2nvvm/build_macos.sh > "$D/air2nvvm-build.log" 2>&1 ); [ -f "$W/build/libair2nvvm.a" ] || { tail -5 "$D/air2nvvm-build.log"; exit 2; }
NVG_VULKAN_INCLUDE=$VK bash "$W/metal/frontal/build_macos.sh" "$D/out" > "$D/bundle-build.log" 2>&1 || { tail -15 "$D/bundle-build.log"; exit 2; }
clang -fobjc-arc -O1 -framework Metal -framework Foundation -framework IOKit "$W/metal/shader/ws_gpu/ws_gpu.m" -o "$D/ws_gpu" || exit 2
S=/System/Library; QC=$S/Frameworks/QuartzCore.framework/Versions/A/Resources/default.metallib
SL=$S/PrivateFrameworks/SkyLight.framework/Versions/A/Resources/SkyLightShaders.air64.metallib
CI=$S/Frameworks/CoreImage.framework/Versions/A/Resources/default.metallib
for f in fixed_frag_lph_cpf fixed_frag_lpf_cpf fixed_vert_lph_gen fixed_vert_lpf_gen; do
  NVG_MT_BUNDLE="$D/out/NVGMetal.bundle" NVG_S3_DUMP_REFUSED="$D/dump" NVG_S3_DUMP_ALL=1 WS_GPU_ONLY=$f \
    perl -e 'alarm 300; exec @ARGV' "$D/ws_gpu" "$W/metal/shader/ws_gpu/jobs.tsv" "$D/out.tsv" pipelines 0 QuartzCore="$QC" SkyLight="$SL" CoreImage="$CI" 2>>"$D/stderr.log"
done
tar czf "$D/dump.tgz" -C "$D" dump out.tsv
echo "== $(grep -c 'PIPE OK' "$D/out.tsv") OK, $(grep -c 'PIPE FAIL' "$D/out.tsv") FAIL; volcados: $(ls "$D/dump" | grep -c '^fresh-.*s0.blob') rechazados, $(ls "$D/dump" | grep -c '^ok-.*s0.blob') aceptados"
echo "$D/dump.tgz"
