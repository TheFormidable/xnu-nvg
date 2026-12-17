#!/usr/bin/env python3
"""gen_assets.py DIR — genera los recursos del patrón NVG v1 (ver pix_core.h) para las pruebas de píxeles de apps reales:
  patron.png           1200x1000, código 0x1234, sRGB (Vista Previa)
  video_h264.mp4       640x480, 30 fps, 12 s, código = índice de cuadro (QuickTime y <video> de Firefox)
  video_hevc.mp4       lo mismo en HEVC (hvc1, que QuickTime abre)
Sin dependencias para el PNG; los vídeos piden ffmpeg con libx264/libx265 (en la nube; se suben hechos al repo)."""
import os, struct, subprocess, sys, zlib

COLS, ROWS, IC = 12, 10, 10

def magenta(c): return c[0] > 180 and c[1] < 90 and c[2] > 180

def palette():
    lv = (0, 85, 170, 255); out = []
    for n in range(64):
        c = (lv[(n >> 4) & 3], lv[(n >> 2) & 3], lv[n & 3])
        if not magenta(c): out.append(c)
    return out[:60]

def check(code):
    code &= 0xffff
    return (code ^ (code >> 4) ^ (code >> 8) ^ (code >> 12)) & 0xf

def frame(w, h, code):
    pal = palette(); bits = (code & 0xffff) | check(code) << 16; rows = []
    for y in range(h):
        cy = y * ROWS // h; r = bytearray()
        for x in range(w):
            cx = x * COLS // w
            if cx in (0, COLS - 1) or cy in (0, ROWS - 1): c = (255, 0, 255)
            elif cy <= 2: v = 255 if bits >> ((cy - 1) * IC + cx - 1) & 1 else 0; c = (v, v, v)
            else: c = pal[(cy - 3) * IC + cx - 1]
            r += bytes(c)
        rows.append(bytes(r))
    return rows

def png(path, w, h, rows):
    def chunk(t, d): return struct.pack('>I', len(d)) + t + d + struct.pack('>I', zlib.crc32(t + d) & 0xffffffff)
    raw = b''.join(b'\x00' + r for r in rows)
    with open(path, 'wb') as f:
        f.write(b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 2, 0, 0, 0))
                + chunk(b'sRGB', b'\x00') + chunk(b'IDAT', zlib.compress(raw, 9)) + chunk(b'IEND', b''))

def video(path, codec, w=640, h=480, fps=30, secs=12):
    args = ['ffmpeg', '-v', 'error', '-y', '-f', 'rawvideo', '-pix_fmt', 'rgb24', '-s', '%dx%d' % (w, h), '-r', str(fps), '-i', '-']
    if codec == 'h264': args += ['-c:v', 'libx264', '-profile:v', 'high', '-crf', '12', '-g', '30']
    else: args += ['-c:v', 'libx265', '-crf', '12', '-x265-params', 'keyint=30:log-level=error', '-tag:v', 'hvc1']
    args += ['-vf', 'scale=out_color_matrix=bt709:out_range=tv', '-pix_fmt', 'yuv420p', '-colorspace', 'bt709', '-color_primaries', 'bt709', '-color_trc', 'bt709',
             '-color_range', 'tv', '-movflags', '+faststart', path]
    p = subprocess.Popen(args, stdin=subprocess.PIPE)
    for i in range(fps * secs): p.stdin.write(b''.join(frame(w, h, i)))
    p.stdin.close()
    if p.wait(): raise SystemExit('ffmpeg falló: ' + path)

if __name__ == '__main__':
    d = sys.argv[1] if len(sys.argv) > 1 else '.'
    os.makedirs(d, exist_ok=True)
    png(os.path.join(d, 'patron.png'), 1200, 1000, frame(1200, 1000, 0x1234))
    if '--sin-video' not in sys.argv:
        video(os.path.join(d, 'video_h264.mp4'), 'h264')
        video(os.path.join(d, 'video_hevc.mp4'), 'hevc')
