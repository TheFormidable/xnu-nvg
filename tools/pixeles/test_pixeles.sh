#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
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
# bloques.c: un R32Float 64x64 con celdas de 8x8 planas (rejilla) y otro con un degradado suave (sin rejilla)
B=${TMPDIR:-/tmp}/bloques.$$; mkdir -p "$B"
cc -O2 -Wall -o "$B/bloques" "$D/bloques.c" -lm
python3 -I - "$B" <<'PY'
import sys, struct
for nm, f in (('rejilla', lambda x, y: float((x // 8 * 7 + y // 8 * 3) % 5)), ('suave', lambda x, y: (x + y) / 128.0)):
    px = b''.join(struct.pack('<f', f(x, y)) for y in range(64) for x in range(64))
    open('%s/%s.nvgp' % (sys.argv[1], nm), 'wb').write(struct.pack('<6I', 0x5047564e, 64, 64, 55, 4, 256) + px)
PY
"$B/bloques" "$B/rejilla.nvgp" "$B/suave.nvgp" | awk '{r[NR]=$6} END {if (r[1] < 3 || r[2] > 1.2) {print "bloques: FALLO", r[1], r[2]; exit 1} print "bloques: rejilla", r[1], "suave", r[2], "ok"}'
rm -rf "$B"
# pases.py: conversión de .nvgp y el segmento «binds» de passes-<pid>.txt
python3 -I "$(dirname "$0")/pases.py" --prueba | tail -1 | grep -q "PASS" || { echo "pases.py: FALLO"; exit 1; }
echo "pases.py: ok"
rm -f "$T"
