#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# limite: 300
# encode with our VideoToolbox encoder, decode on the GPU and on the CPU: the same frames
. "$(dirname "$0")/comun"
falta "$P/vtenc"; falta "$P/vtref"; falta "$B/Contents/MacOS/NVGVideoDecoder"
. "$(dirname "$0")/../../tanda/lib-cc.sh"
PL=$B/Contents/MacOS/NVGVideoDecoder; export NVGMETAL_VIDEO=0
# 90 frames: vtenc wants two key frames and there is one every 60 (with 60 frames it failed every time)
for c in avc1 hvc1; do
  out=$(NVGVIDEO_PLUGIN=$PL "$P/vtenc" --codec $c --size 1280x720 --frames 90 "$1/$c.mp4" 2>&1); rc=$?; echo "$out"
  [ $rc = 0 ] || { echo "FAIL codificar $c: $(printf '%s\n' "$out" | grep -aE '^(encode|decoded|[0-9]+ samples)' | sed 's/.*key frames at/key frames at/' | tr '\n' ' ')"; exit 1; }
  "$P/vtref" --sw --frames 90 "$1/$c.mp4" "$1/$c-sw.md5" || { echo "FAIL decodificar en CPU $c"; exit 1; }
  NVGVIDEO_PLUGIN=$PL "$P/vtref" --hw --frames 90 "$1/$c.mp4" "$1/$c-hw.md5" || { echo "FAIL decodificar en GPU $c"; exit 1; }
  r=$(md5_iguales "$1/$c-sw.md5" "$1/$c-hw.md5"); echo "$c: $r"; case $r in PASS*) ;; *) echo "FAIL $c $r"; exit 1 ;; esac
done
