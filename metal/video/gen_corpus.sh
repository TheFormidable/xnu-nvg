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
# 4K clips (20 frames) to time the frame read at real sizes
big="-f lavfi -i testsrc2=size=3840x2160:rate=30 -frames:v 20 -pix_fmt yuv420p"
$q $big -c:v libx264 -profile:v high -b:v 4M -f h264 h264_4k.264
$q $big -c:v libx265 -b:v 4M -x265-params log-level=error -f hevc hevc_4k.265
# VP9 and AV1: an encoder missing from this FFmpeg only skips its clips (try)
try() { "$@" 2>/dev/null || echo "gen_corpus: skipped $(basename "$*" | tr ' ' _ | cut -c1-40) (encoder not available)" >&2; }
src2="-f lavfi -i testsrc2=size=640x360:rate=30 -t 2"
try $q $src -c:v libvpx-vp9 -b:v 300k -g 30 -f ivf vp9_p0.ivf
try $q $src2 -c:v libvpx-vp9 -b:v 400k -g 60 -auto-alt-ref 1 -lag-in-frames 16 -aq-mode 3 -f ivf vp9_arf_seg.ivf
try $q $src2 -c:v libvpx-vp9 -b:v 600k -g 30 -tile-columns 2 -tile-rows 1 -error-resilient 1 -f ivf vp9_tiles_er.ivf
try $q $src2 -c:v libvpx-vp9 -pix_fmt yuv420p10le -profile:v 2 -b:v 500k -g 30 -f ivf vp9_p2.ivf
try $q $src2 -c:v libvpx-vp9 -pix_fmt yuv444p -profile:v 1 -b:v 500k -g 30 -f ivf vp9_p1_444_refused.ivf
try $q $src -c:v libaom-av1 -cpu-used 8 -b:v 300k -g 30 -f ivf av1_main.ivf
try $q $src2 -c:v libaom-av1 -cpu-used 4 -b:v 400k -g 60 -lag-in-frames 16 -aom-params enable-restoration=1:deltaq-mode=1 -f ivf av1_arf_lr.ivf
try $q $src2 -c:v libaom-av1 -cpu-used 8 -b:v 500k -g 30 -tile-columns 2 -tile-rows 1 -aom-params sb-size=128:aq-mode=1 -f ivf av1_tiles.ivf
try $q $src2 -c:v libaom-av1 -cpu-used 8 -b:v 500k -g 30 -aom-params film-grain-test=2 -f ivf av1_grain.ivf
try $q $src2 -c:v libaom-av1 -cpu-used 8 -pix_fmt yuv420p10le -b:v 500k -g 30 -f ivf av1_10bit.ivf
# zoom: libaom answers with global motion (rotation/zoom models, subexp-coded parameters)
try $q -f lavfi -i testsrc2=size=320x240:rate=30 -vf "zoompan=z='1+0.01*on':d=1:s=320x240:fps=30,format=yuv420p10le" -frames:v 30 -c:v libaom-av1 -cpu-used 4 -aom-params enable-global-motion=1 -f ivf av1_globalmotion.ivf
try $q $src2 -c:v libaom-av1 -cpu-used 8 -b:v 500k -g 30 -error-resilient 1 -aom-params tune-content=screen -f ivf av1_er_sc.ivf
try $q $src2 -c:v libaom-av1 -cpu-used 8 -pix_fmt yuv444p -b:v 800k -g 30 -f ivf av1_444_refused.ivf
try $q $src2 -c:v libaom-av1 -cpu-used 8 -pix_fmt gray -b:v 300k -g 30 -f ivf av1_mono_refused.ivf
try $q $src2 -c:v libaom-av1 -cpu-used 8 -still-picture 1 -frames:v 1 -f ivf av1_still.ivf
try $q $src2 -c:v libsvtav1 -b:v 500k -g 30 -svtav1-params superres-mode=1:superres-denom=12 -f ivf av1_svt_superres.ivf
try $q $src2 -c:v libsvtav1 -b:v 500k -g 30 -svtav1-params resize-mode=1:resize-denom=12 -f ivf av1_svt_resize.ivf
try $q $src2 -c:v libsvtav1 -b:v 500k -g 30 -f ivf av1_svt.ivf
try $q $src2 -c:v librav1e -b 500k -g 30 -f ivf av1_rav1e.ivf
for f in *.264 *.265 *.ivf; do
  [ -e "$f" ] || continue
  # -autoscale 0: a clip that changes size (av1_svt_resize) is hashed at the size of each frame, not scaled to the first one
  ffmpeg -hide_banner -loglevel error -y -i "$f" -autoscale 0 -f framemd5 -fps_mode passthrough "${f%.*}.md5" 2>/dev/null || true
done
ls -la
