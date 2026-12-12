#!/bin/bash
# Runs on the GPU: the H.264/HEVC clips and the AV1/VP9 IVF clips through VideoToolbox with NVGVideoDecoder registered in the process. Installs nothing.
cd "$(dirname "$0")" || exit 1
export NVGVIDEO_PLUGIN="$PWD/NVGVideoDecoder.bundle/Contents/MacOS/NVGVideoDecoder"
for c in h264_high.264 h264_crop.264 h264_base_slices.264 h264_mbaff.264 h264_pyramid_cqm.264 hevc_main.265 hevc_main10.265 hevc_slices.265 $(cd corpus && ls *.ivf); do
    perl -e 'alarm 30; exec @ARGV' ./vthw corpus/$c > vt-$c.txt 2>&1; rc=$?
    grep -a '^corpus/' vt-$c.txt || { echo "corpus/$c: sin resultado, rc=$rc"; grep -a '^plugin:' vt-$c.txt; }
    [ $rc = 142 ] && { echo "COLGADO $c: no lo repitas"; exit 1; }
done
echo "== fin"
