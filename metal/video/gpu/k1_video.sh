#!/bin/bash
# Runs on the GPU (K1, Isaac only). Needs next to it: nvgvideo_gpu, vthw, corpus/, bundle.txt (the NVGMetal.bundle under test).
#   k1_video.sh antes     the bundle not installed yet: decode and encode with its runtime
#   k1_video.sh despues   installed and rebooted: apps' path through VideoToolbox, and WindowServer's memory for a minute
cd "$(dirname "$0")" || exit 1
B=$(cat bundle.txt); bad=0
lim() { # seconds, name, command...: output in name.txt; stops everything on a hang
  local s=$1 n=$2; shift 2
  perl -e 'alarm shift; exec @ARGV' "$s" "$@" > "$n.txt" 2>&1; rc=$?
  [ $rc = 142 ] && { echo "COLGADO $n: no lo repitas"; exit 1; }
  return 0
}
show() { grep -aE "$2" "$1.txt" | tail -1 | grep . || { echo "$1: sin resultado, rc=$rc"; bad=1; }; grep -aqE "$2.*PASS" "$1.txt" || bad=1; }
case ${1:-} in
antes)
  for c in h264_high.264 hevc_main10.265 vp9_p0.ivf av1_grain.ivf; do lim 30 "dec-$c" ./nvgvideo_gpu --runtime "$B/Contents/MacOS/NVGMetal" "corpus/$c"; show "dec-$c" '^corpus/'; done
  for k in h264 hevc av1; do lim 60 "enc-$k" ./nvgvideo_gpu --runtime "$B/Contents/MacOS/NVGMetal" --encode $k 8 1920 1080 60 0 "enc-$k.bin"; show "enc-$k" '^encode'; done
  ;;
despues)
  [ "$(shasum -a 256 < "$B/Contents/MacOS/NVGMetal")" = "$(shasum -a 256 < /Library/GPUBundles/NVGMetal.bundle/Contents/MacOS/NVGMetal)" ] || { echo "el bundle instalado no es $B"; exit 1; }
  unset NVGVIDEO_PLUGIN
  for c in h264_high.264 h264_crop.264 h264_base_slices.264 h264_pyramid_cqm.264 hevc_main.265 hevc_main10.265 hevc_slices.265; do lim 30 "vt-$c" ./vthw --auto "corpus/$c"; show "vt-$c" '^corpus/.*hardware yes'; done
  lim 30 vt-entrelazado ./vthw --auto --any corpus/h264_mbaff.264; show vt-entrelazado '^corpus/.*hardware no'
  w=$(pgrep -x WindowServer); a=$(ps -o rss= -p "$w"); sleep 60; b=$(ps -o rss= -p "$w")
  echo "WindowServer: $((a / 1024)) MB -> $((b / 1024)) MB en 60 s"
  ;;
*) echo "uso: $0 antes|despues"; exit 2 ;;
esac
[ $bad = 0 ] && echo "== TODO PASS" || echo "== HAY FALLOS"
