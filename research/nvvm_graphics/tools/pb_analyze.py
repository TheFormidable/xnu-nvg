#!/usr/bin/env python3
"""What the proprietary ICD's pipeline and shader-object binaries carry (S3 probe, research/nvvm_graphics/pb).

usage: pb_analyze.py <run dir of pb-run.sh>
For every exported blob (<x>/pb-<i>.bin, <x>/so-0.bin) of processes a and b:
  - size, byte entropy, known magics (NVuc, ELF, LLVM bitcode 'BC\\xc0\\xde', GLVC strings, SPIR-V, zlib/zstd/lz4 frames)
  - where each section of every NVuc the hook captured in hook-<x>/ sits inside the blob (exact match), and failing
    that, how many of its 16-byte instructions occur anywhere in the blob
  - whether a's and b's blobs of the same shader are byte-identical (a deterministic export)
Nothing is inferred beyond what matches byte for byte."""
import glob
import math
import os
import sys
import zlib

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import nvuc  # noqa: E402

MAGICS = {b'NVuc': 'NVuc', b'\x7fELF': 'ELF', b'BC\xc0\xde': 'LLVM bitcode', b'\x03\x02\x23\x07': 'SPIR-V',
          b'\x28\xb5\x2f\xfd': 'zstd', b'\x04\x22\x4d\x18': 'lz4 frame', b'glvSOLIDVersion': 'GLVC yaml',
          b'GLVC': 'GLVC', b'dp:\n': 'yaml dp'}


def entropy(b):
    if not b:
        return 0.0
    c = [0] * 256
    for x in b:
        c[x] += 1
    return -sum(n / len(b) * math.log2(n / len(b)) for n in c if n)


def finds(b, pat, cap=8):
    out, i = [], b.find(pat)
    while i >= 0 and len(out) < cap:
        out.append(i)
        i = b.find(pat, i + 1)
    return out


def zlib_streams(b):
    out = []
    for i in range(len(b) - 2):
        if b[i] == 0x78 and b[i + 1] in (0x01, 0x5e, 0x9c, 0xda) and (b[i] * 256 + b[i + 1]) % 31 == 0:
            try:
                d = zlib.decompressobj().decompress(b[i:], 1 << 24)
            except zlib.error:
                continue
            if len(d) >= 64:
                out.append((i, d))
    return out


def nvucs(hookdir):
    for f in sorted(glob.glob(os.path.join(hookdir, '*.nvuc'))):
        b = open(f, 'rb').read()
        try:
            info, _ = nvuc.parse(b)
        except SystemExit:
            continue
        yield os.path.basename(f), b, info


def report(blob, name, hookdir):
    print(f'{name}: {len(blob)} bytes, entropy {entropy(blob):.2f} bits/byte')
    for m, what in MAGICS.items():
        at = finds(blob, m)
        if at:
            print(f'  {what} at {", ".join(hex(x) for x in at)}')
    hay = [('blob', blob)] + [(f'zlib@{hex(o)}', d) for o, d in zlib_streams(blob)]
    for label, d in hay[1:]:
        print(f'  {label}: inflates to {len(d)} bytes')
    for fn, b, info in nvucs(hookdir):
        print(f'  {fn} ({len(b)} bytes, {len(info["sections"])} sections):')
        for i, s in enumerate(info['sections']):
            if s['off'] is None or not s['size']:
                continue
            sec = b[s['off']:s['off'] + s['size']]
            hits = [(label, finds(d, sec, 2)) for label, d in hay]
            hits = [(label, at) for label, at in hits if at]
            line = f'    section {i} kind {s["kind"]} {s["size"]} bytes: '
            if hits:
                line += '; '.join(f'{label} {", ".join(hex(x) for x in at)}' for label, at in hits)
            elif s['kind'] == 1:
                ins = [sec[k:k + 16] for k in range(0, len(sec) - 15, 16)]
                n = sum(any(x in d for _, d in hay) for x in ins)
                line += f'not found whole; {n}/{len(ins)} instructions occur'
            else:
                line += 'not found'
            print(line)


def main():
    run = sys.argv[1]
    blobs = {}
    for x in ('a', 'b'):
        for f in sorted(glob.glob(os.path.join(run, x, '*.bin'))):
            b = open(f, 'rb').read()
            blobs[(x, os.path.basename(f))] = b
            report(b, f'{x}/{os.path.basename(f)}', os.path.join(run, f'hook-{x}'))
    for (x, n), b in blobs.items():
        if x == 'a' and ('b', n) in blobs:
            o = blobs[('b', n)]
            diff = sum(p != q for p, q in zip(b, o)) + abs(len(b) - len(o))
            print(f'{n}: a and b {"identical" if not diff else f"differ in {diff} bytes"}')


if __name__ == '__main__':
    main()
