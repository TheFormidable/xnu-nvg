#!/bin/sh
# Host tests of NVGVideo (Linux or macOS, no GPU): header parsers against FFmpeg's trace_headers (element by element, bits
# included), the DPB against FFmpeg's output order, and the Vulkan Video backend against a double of the driver that checks
# the spec rules (begin/end scope, slot indexes, start codes, aligned ranges, layouts, crop read-back).  usage: test_video.sh [CORPUS_DIR]
# Needs ffmpeg/ffprobe (libx264, libx265) and Vulkan headers: $NVG_VULKAN_INCLUDE, vendor-local/Vulkan-Headers/include or the system's.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../.." && pwd)
tmp=${TMPDIR:-/tmp}/nvg-video-test.$$
mkdir -p "$tmp"; trap 'rm -rf "$tmp"' EXIT
cc=${CC:-cc}
for t in ffmpeg ffprobe python3; do command -v $t >/dev/null || { echo "test_video.sh skipped: no $t"; exit 0; }; done
inc=
for d in "${NVG_VULKAN_INCLUDE:-}" "$root/vendor-local/Vulkan-Headers/include"; do
    [ -n "$d" ] && [ -r "$d/vulkan/vulkan_core.h" ] && { inc="-I$d"; break; }
done
if [ -z "$inc" ] && [ ! -r /usr/include/vulkan/vulkan_core.h ]; then echo "test_video.sh skipped: no Vulkan headers"; exit 0; fi
corpus=${1:-$tmp/corpus}
[ -d "$corpus" ] && [ -n "$(ls "$corpus" 2>/dev/null)" ] || sh "$here/gen_corpus.sh" "$corpus" >/dev/null
export ASAN_OPTIONS=detect_leaks=0
san="-fsanitize=address,undefined -fno-omit-frame-pointer"
cflags="-std=gnu11 -O1 -g -Wall -Wextra -Werror -Wno-missing-field-initializers $san -I$here $inc"
srcs="$here/nvg_nal.c $here/nvg_h264.c $here/nvg_hevc.c"
fsrcs="$here/nvg_av1.c $here/nvg_vp9.c $here/nvg_fdpb.c"
$cc $cflags -o "$tmp/dump" "$here/dump_headers.c" $srcs $fsrcs
$cc $cflags -o "$tmp/dpb" "$here/test_dpb.c" $srcs "$here/nvg_dpb.c"
$cc $cflags -o "$tmp/dpbu" "$here/test_dpb_unit.c" "$here/nvg_dpb.c" $srcs
$cc $cflags -o "$tmp/vid" "$here/test_video.c" "$here/nvg_video.c" "$here/nvg_vdec.c" "$here/nvg_vdec_session.c" "$here/nvg_vdec_pic.c" "$here/nvg_vdec_frame.c" "$here/nvg_vdec_read.c" "$here/nvg_vdec_probe.c" "$here/nvg_venc.c" "$here/nvg_venc_params.c" "$here/nvg_venc_frame.c" "$here/nvg_vt.c" $srcs "$here/nvg_dpb.c" $fsrcs -lpthread
"$tmp/vid" profiles || { echo "test_video profiles FAIL"; exit 1; }
$cc $cflags -o "$tmp/vtenc" "$here/test_vtenc.c" "$here/nvg_vtenc.c" "$here/nvg_av1.c" "$here/nvg_nal.c"
$cc $cflags -o "$tmp/fuzz" "$here/fuzz_parsers.c" "$here/nvg_vtenc.c" $srcs "$here/nvg_av1.c" "$here/nvg_vp9.c"
$cc $cflags -o "$tmp/venc" "$here/test_venc.c" "$here/nvg_video.c" "$here/nvg_vdec.c" "$here/nvg_vdec_session.c" "$here/nvg_vdec_pic.c" "$here/nvg_vdec_frame.c" "$here/nvg_vdec_read.c" "$here/nvg_vdec_probe.c" "$here/nvg_venc.c" "$here/nvg_venc_params.c" "$here/nvg_venc_frame.c" $srcs "$here/nvg_dpb.c" $fsrcs -lpthread
"$tmp/venc" | tail -1 | grep -q "test_venc PASS" || { "$tmp/venc"; echo "test_venc FAIL"; exit 1; }
"$tmp/dpbu"
n=0
for f in "$corpus"/h264_*.264 "$corpus"/hevc_*.265; do
    [ -e "$f" ] || continue
    case $f in *.264) codec=h264;; *) codec=hevc;; esac
    python3 -I "$here/cmp_trace.py" $codec "$f" "$tmp/dump" >/dev/null || { echo "cmp_trace FAIL $f"; exit 1; }
    ffprobe -v error -select_streams v -show_entries frame=pkt_pos -of csv=p=0 "$f" | tr -d ',' > "$tmp/pos.txt"
    "$tmp/dpb" $codec "$f" "$tmp/pos.txt"
    "$tmp/vid" $codec "$f"
    "$tmp/vid" vt-$codec "$f"
    "$tmp/vtenc" $codec "$f" | tail -1 | grep -q PASS || { "$tmp/vtenc" $codec "$f"; exit 1; }
    "$tmp/fuzz" $codec "$f" ${NVG_FUZZ_ITER:-3000} >/dev/null   # mutated NALs under ASan/UBSan (longer runs: NVG_FUZZ_ITER)
    n=$((n + 1))
done
cmp_ivf() { out=$(python3 -I "$here/cmp_ivf.py" $codec "$f" "$tmp/dump" 2>&1) || { echo "$out" | head -20; echo "cmp_ivf FAIL $f"; exit 1; }; }
# AV1 and VP9: header parsers against trace_headers (element by element), then the backend against the double of the driver
m=0
for f in "$corpus"/vp9_*.ivf "$corpus"/av1_*.ivf; do
    [ -e "$f" ] || continue
    b=$(basename "$f" .ivf); case $b in vp9_*) codec=vp9;; *) codec=av1;; esac
    frames=$(grep -vc '^#' "$corpus/$b.md5" 2>/dev/null || echo 0)
    case $b in
    *_refused) cmp_ivf; "$tmp/vid" $codec "$f" - 0 refused;;
    *grain*) cmp_ivf; "$tmp/vid" $codec "$f" - "$frames" grain; "$tmp/vid" $codec "$f" - "$frames" grain-coincide;;
    *) cmp_ivf; "$tmp/vid" $codec "$f" - "$frames"; "$tmp/vid" vt-$codec "$f" "$frames";;
    esac
    case $b in *_refused) ;; *) "$tmp/fuzz" $codec "$f" ${NVG_FUZZ_ITER:-1000} >/dev/null;; esac
    if [ $codec = av1 ]; then   # av1C of the VideoToolbox encoder against FFmpeg's MP4 muxer
        ffmpeg -v error -y -i "$f" -c copy -frames:v 1 "$tmp/av1c.mp4"
        ours=$("$tmp/vtenc" av1 "$f" | grep '^av1C'); ref=$(python3 -I "$here/av1c_ref.py" "$tmp/av1c.mp4")
        [ "$ours" = "$ref" ] || { echo "av1C FAIL $f: ours $ours, FFmpeg $ref"; exit 1; }
    fi
    m=$((m + 1))
done
# VP9 superframes with several frames in one packet and one-byte show_existing_frame packets (what the encoders above do not emit)
if [ -e "$corpus/vp9_p0.ivf" ]; then
    want=$(python3 -I "$here/synth_vp9.py" "$corpus/vp9_p0.ivf" "$tmp/vp9_synth.ivf")
    "$tmp/vid" vp9 "$tmp/vp9_synth.ivf" - "$want"; m=$((m + 1))
fi
[ $((n + m)) -gt 0 ] || { echo "no clips"; exit 1; }
echo "test_video.sh PASS ($n H.264/HEVC clips, $m AV1/VP9 clips)"
