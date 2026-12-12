#!/bin/bash
# metal/shader/ws_gpu/ws_hang.sh: one batch on the K1 (no sudo, no reboot): which dispatch shape hangs convert_rgb8_to_rgba8_texture
# and fbs_slice_trilinear (Xid 109 in ws_gpu), stops after 4 hangs; then the 4 path_blit_* fragments with the attachments their
# [[color(n)]] needs (ws_gpu WS_GPU_ONLY). Output: k1-results/ws-hang-<date>/
set -u
H=$(cd "$(dirname "$0")" && pwd); X=$(cd "$H/../../.." && pwd)
D=$X/k1-results/ws-hang-$(date +%Y%m%d-%H%M%S); mkdir -p "$D" || exit 2
CI=/System/Library/Frameworks/CoreImage.framework/Versions/A/Resources/default.metallib
clang -fobjc-arc -O1 -framework Metal -framework Foundation "$H/ws_hang.m" -o "$D/ws_hang" || exit 2
t0=$(date '+%Y-%m-%d %H:%M:%S'); hangs=0
for job in "convert_rgb8_to_rgba8_texture nowrite" "convert_rgb8_to_rgba8_texture tg1" "convert_rgb8_to_rgba8_texture tg32" \
           "convert_rgb8_to_rgba8_texture tg8x8" "convert_rgb8_to_rgba8_texture rgba8" "convert_rgb8_to_rgba8_texture data" \
           "fbs_slice_trilinear tg1" "fbs_slice_trilinear tg32" "fbs_slice_trilinear tg8x8"; do
  [ $hangs -ge 4 ] && { echo "PARADA: 4 cuelgues" | tee -a "$D/hang.txt"; break; }
  set -- $job
  perl -e 'alarm 30; exec @ARGV' "$D/ws_hang" "$CI" "$1" "$2" 2>>"$D/stderr.log" | tee -a "$D/hang.txt"
  [ "${PIPESTATUS[0]}" -eq 5 ] && { hangs=$((hangs+1)); sleep 5; }
done
clang -fobjc-arc -O1 -framework Metal -framework Foundation -framework IOKit "$H/ws_gpu.m" -o "$D/ws_gpu" || exit 2
S=/System/Library; QC=$S/Frameworks/QuartzCore.framework/Versions/A/Resources/default.metallib
SL=$S/PrivateFrameworks/SkyLight.framework/Versions/A/Resources/SkyLightShaders.air64.metallib
for f in path_blit_frag_lpf path_blit_frag_eo_lpf path_blit_frag_lph path_blit_frag_eo_lph; do
  WS_GPU_ONLY=$f perl -e 'alarm 120; exec @ARGV' "$D/ws_gpu" "$H/jobs.tsv" "$D/fetch.tsv" run 0 QuartzCore="$QC" SkyLight="$SL" CoreImage="$CI" 2>>"$D/stderr.log"
done
log show --start "$t0" --predicate 'eventMessage CONTAINS "Xid"' --style compact 2>/dev/null | grep -v ' log\[' > "$D/xid.txt"
echo "== cuelgues: $hangs"; cat "$D/hang.txt"; echo "== path_blit"; grep -v "RUN -" "$D/fetch.tsv" | cut -f4-8 | cut -c1-200; echo "== Xid"; grep -c Xid "$D/xid.txt"; grep Xid "$D/xid.txt" | cut -c1-160
