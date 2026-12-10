#!/bin/sh
# Generates the reference corpus with FFmpeg (libx264/libx265/libvpx-vp9/libaom): short clips that exercise the parsers
# and the DPB (B-frames, pyramids, MMCO, multi-slice, scaling lists, interlace, 10-bit). Also writes <name>.md5 with the md5 of
# every decoded frame (FFmpeg's software decoder: the bit-exact oracle for GPU runs on the K1).  usage: gen_corpus.sh OUT_DIR
set -eu
out=${1:?out dir}
mkdir -p "$out"; cd "$out"
src="-f lavfi -i testsrc2=size=320x192:rate=30 -t 2"
q="ffmpeg -hide_banner -loglevel error -y"
$q $src -c:v libx264 -profile:v high -bf 2 -g 30 -f h264 h264_high.264
$q $src -c:v libx264 -profile:v baseline -x264-params slices=4:cabac=0 -f h264 h264_base_slices.264
$q $src -c:v libx264 -profile:v high -bf 3 -x264-params b-pyramid=normal:ref=5:weightp=2:cqm=jvt:keyint=45 -f h264 h264_pyramid_cqm.264
$q $src -c:v libx264 -profile:v high -flags +ildct+ilme -x264-params interlaced=1:tff=1 -f h264 h264_mbaff.264
$q $src -c:v libx264 -profile:v high10 -pix_fmt yuv420p10le -f h264 h264_high10.264
$q $src -c:v libx264 -profile:v high -x264-params crop-rect=0,0,0,0 -vf scale=316:190,setsar=1 -f h264 h264_crop.264
$q $src -c:v libx265 -x265-params log-level=error:bframes=3:keyint=30 -f hevc hevc_main.265
$q $src -c:v libx265 -pix_fmt yuv420p10le -x265-params log-level=error:bframes=4:b-pyramid=1:ref=4:keyint=45:scaling-list=default -f hevc hevc_main10.265
$q $src -c:v libx265 -x265-params log-level=error:slices=3:wpp=1:weightp=1:keyint=20:open-gop=1 -f hevc hevc_slices.265
$q $src -c:v libvpx-vp9 -b:v 300k -g 30 -f ivf vp9_p0.ivf
$q $src -c:v libaom-av1 -cpu-used 8 -b:v 300k -g 30 -f ivf av1_main.ivf
for f in *.264 *.265 *.ivf; do
  [ -e "$f" ] || continue
  ffmpeg -hide_banner -loglevel error -y -i "$f" -f framemd5 -fps_mode passthrough "${f%.*}.md5" 2>/dev/null || true
done
ls -la
