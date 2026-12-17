#!/bin/sh
# SPDX-License-Identifier: Apache-2.0
# Test de host de tools/pixeles: autoprueba de pix_core/pix_eval y, si hay ffmpeg, los vídeos de recursos/ decodificados
# cuadro a cuadro (BT.709 rango limitado, como los decodifica macOS) con el código de cada cuadro.
set -e
D=$(cd "$(dirname "$0")" && pwd); T=${TMPDIR:-/tmp}/pix_test.$$
cc -O2 -Wall -o "$T" "$D/pix_test.c" "$D/pix_core.c" "$D/pix_eval.c" -lm
"$T"
if command -v ffmpeg >/dev/null; then
  for v in h264 hevc; do
    ffmpeg -v error -i "$D/recursos/video_$v.mp4" -vf scale=in_color_matrix=bt709:in_range=tv -f rawvideo -pix_fmt rgba - \
      | "$T" frames 640 480 | tail -1 | sed "s/^/video_$v: /"
  done
fi
python3 -I - "$D" <<'PY'
import sys, zlib, struct
p = open(sys.argv[1] + '/recursos/patron.png', 'rb').read()
assert p[:8] == b'\x89PNG\r\n\x1a\n' and b'sRGB' in p, 'patron.png sin sRGB'
print('patron.png: PNG sRGB ok')
PY
rm -f "$T"
