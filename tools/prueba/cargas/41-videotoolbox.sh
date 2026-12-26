#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# limite: 300
# encode with our VideoToolbox encoder, decode on the GPU and on the CPU: the same frames
. "$(dirname "$0")/comun"
falta "$P/vtenc"; falta "$P/vtref"; falta "$B/Contents/MacOS/NVGVideoDecoder"
. "$(dirname "$0")/../../tanda/lib-cc.sh"
PL=$B/Contents/MacOS/NVGVideoDecoder; export NVGMETAL_VIDEO=0
for c in avc1 hvc1; do
  NVGVIDEO_PLUGIN=$PL "$P/vtenc" --codec $c --size 1280x720 --frames 60 "$1/$c.mp4" || { echo "FAIL codificar $c"; exit 1; }
  "$P/vtref" --sw --frames 60 "$1/$c.mp4" "$1/$c-sw.md5" || { echo "FAIL decodificar en CPU $c"; exit 1; }
  NVGVIDEO_PLUGIN=$PL "$P/vtref" --hw --frames 60 "$1/$c.mp4" "$1/$c-hw.md5" || { echo "FAIL decodificar en GPU $c"; exit 1; }
  r=$(md5_iguales "$1/$c-sw.md5" "$1/$c-hw.md5"); echo "$c: $r"; case $r in PASS*) ;; *) echo "FAIL $c $r"; exit 1 ;; esac
done
