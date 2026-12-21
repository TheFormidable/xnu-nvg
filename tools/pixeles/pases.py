#!/usr/bin/env python3
# Volcado por pases de NVGMetal (NVG_PASS_DUMP=<dir>, NVGMTLPresent.m): cada <dir>/p<pid>-<orden>-<k>.nvgp a PNG y, por
# imagen, una medida de rejilla (autocorrelación de la luminancia a 1..8 px en x e y sobre el centro). Sin dependencias.
#   pases.py <dir> [salida]       convierte y mide (salida: <dir>/png)
#   pases.py --prueba             prueba de host: un .nvgp sintético de cada formato con una rejilla de 4 px
# Formatos: RGBA8/BGRA8 (+sRGB), RGBA16F, RG16F, R16F, R32F, RGBA32F, RGB10A2, RG11B10F, R8, RG8. Los demás se anotan.
import os, struct, sys, zlib

MAGIC = 0x5047564e

def half(h):
    s = (h >> 15) & 1; e = (h >> 10) & 31; m = h & 1023
    v = (m / 1024.0) * 2 ** -14 if e == 0 else (float('inf') if e == 31 else (1 + m / 1024.0) * 2 ** (e - 15))
    return -v if s else v

def f11(v, mb):   # 11/10-bit unsigned float (5-bit exponent)
    e = v >> mb; m = v & ((1 << mb) - 1)
    return (m / (1 << mb)) * 2 ** -14 if e == 0 else (1 + m / (1 << mb)) * 2 ** (e - 15)

# MTLPixelFormat -> (bytes, function bytes -> (r, g, b) in 0..1)
def fmt(pf):
    u8 = lambda b, i: b[i] / 255.0
    t = {
        70: (4, lambda b: (u8(b, 0), u8(b, 1), u8(b, 2))), 71: (4, lambda b: (u8(b, 0), u8(b, 1), u8(b, 2))),
        80: (4, lambda b: (u8(b, 2), u8(b, 1), u8(b, 0))), 81: (4, lambda b: (u8(b, 2), u8(b, 1), u8(b, 0))),
        10: (1, lambda b: (u8(b, 0),) * 3), 30: (2, lambda b: (u8(b, 0), u8(b, 1), 0.0)),
        25: (2, lambda b: (half(struct.unpack_from('<H', b)[0]),) * 3),
        55: (4, lambda b: (struct.unpack_from('<f', b)[0],) * 3),
        252: (4, lambda b: (struct.unpack_from('<f', b)[0],) * 3), 260: (4, lambda b: (struct.unpack_from('<f', b)[0],) * 3),   # Depth32Float; D32S8 dumped as its depth
        65: (4, lambda b: (half(struct.unpack_from('<H', b, 0)[0]), half(struct.unpack_from('<H', b, 2)[0]), 0.0)),
        115: (8, lambda b: tuple(half(struct.unpack_from('<H', b, 2 * i)[0]) for i in range(3))),
        125: (16, lambda b: struct.unpack_from('<3f', b)),
        90: (4, lambda b: (lambda v: ((v & 1023) / 1023.0, ((v >> 10) & 1023) / 1023.0, ((v >> 20) & 1023) / 1023.0))(struct.unpack_from('<I', b)[0])),
        92: (4, lambda b: (lambda v: (f11(v & 2047, 6), f11((v >> 11) & 2047, 6), f11(v >> 22, 5)))(struct.unpack_from('<I', b)[0])),
    }
    return t.get(pf)

def read(p):
    d = open(p, 'rb').read()
    magic, w, h, pf, bpb, row = struct.unpack_from('<6I', d)
    if magic != MAGIC: raise ValueError('not NVGP')
    return w, h, pf, bpb, row, d[24:]

def to_rgb(w, h, pf, bpb, row, px):
    f = fmt(pf)
    if not f or f[0] != bpb: return None
    n, conv = f
    out = []
    for y in range(h):
        r = []
        for x in range(w):
            c = conv(px[y * row + x * n: y * row + x * n + n])
            r.append(tuple(max(0.0, min(1.0, v if v == v else 0.0)) for v in c))
        out.append(r)
    return out

def png(path, img):
    h = len(img); w = len(img[0])
    raw = b''.join(b'\0' + bytes(int(v * 255 + 0.5) for p in r for v in p) for r in img)
    def chunk(t, d): return struct.pack('>I', len(d)) + t + d + struct.pack('>I', zlib.crc32(t + d) & 0xffffffff)
    open(path, 'wb').write(b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 2, 0, 0, 0)) +
                           chunk(b'IDAT', zlib.compress(raw, 6)) + chunk(b'IEND', b''))

def grid(img, n=64):
    h = len(img); w = len(img[0]); n = min(n, w, h)
    x0, y0 = (w - n) // 2, (h - n) // 2
    lum = [[sum(img[y0 + y][x0 + x]) / 3 for x in range(n)] for y in range(n)]
    m = sum(map(sum, lum)) / n / n; v = sum((a - m) ** 2 for r in lum for a in r) / n / n
    if v < 1e-9: return 'flat'
    def ac(dx, dy):
        s = [(lum[y][x] - m) * (lum[y + dy][x + dx] - m) for y in range(n - dy) for x in range(n - dx)]
        return sum(s) / len(s) / v
    return 'x ' + ' '.join('%+.2f' % ac(d, 0) for d in range(1, 9)) + ' | y ' + ' '.join('%+.2f' % ac(0, d) for d in range(1, 9))

def run(d, out):
    os.makedirs(out, exist_ok=True)
    for f in sorted(x for x in os.listdir(d) if x.endswith('.nvgp')):
        w, h, pf, bpb, row, px = read(os.path.join(d, f))
        img = to_rgb(w, h, pf, bpb, row, px)
        if img is None: print('%s %dx%d format %d: not converted' % (f, w, h, pf)); continue
        png(os.path.join(out, f[:-5] + '.png'), img)
        print('%s %dx%d format %d: %s' % (f, w, h, pf, grid(img)))

def prueba():
    import tempfile
    d = tempfile.mkdtemp()
    cases = {70: lambda on: bytes([255 if on else 0] * 3 + [255]), 115: lambda on: struct.pack('<4H', *([0x3c00 if on else 0] * 3 + [0x3c00])),
             90: lambda on: struct.pack('<I', (1023 | 1023 << 10 | 1023 << 20) if on else 0)}
    fails = 0
    for pf, px in cases.items():
        w = h = 32; data = b''.join(px((x // 4 + y // 4) % 2 == 0) for y in range(h) for x in range(w))
        bpb = len(px(True))
        open(os.path.join(d, 'p1-000-%d.nvgp' % pf), 'wb').write(struct.pack('<6I', MAGIC, w, h, pf, bpb, w * bpb) + data)
        img = to_rgb(*read(os.path.join(d, 'p1-000-%d.nvgp' % pf)))
        ok = img and img[0][0] == (1.0, 1.0, 1.0) and img[0][4] == (0.0, 0.0, 0.0) and float(grid(img, 32).split('|')[0].split()[4]) < -0.9
        print('format %d: %s' % (pf, 'PASS' if ok else 'FAIL')); fails += not ok
    run(d, os.path.join(d, 'png'))
    print('pases.py prueba: %s' % ('PASS' if not fails else 'FAIL'))
    return 1 if fails else 0

if __name__ == '__main__':
    if sys.argv[1:] == ['--prueba']: sys.exit(prueba())
    if len(sys.argv) < 2: print(__doc__ or 'uso: pases.py <dir> [salida] | --prueba'); sys.exit(2)
    run(sys.argv[1], sys.argv[2] if len(sys.argv) > 2 else os.path.join(sys.argv[1], 'png'))
