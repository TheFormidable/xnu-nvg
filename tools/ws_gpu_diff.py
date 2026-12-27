#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Pixel oracle for WindowServer's shaders: compares two WS_GPU_DUMP dirs of ws_gpu (A = normal boot with the
reference driver or Apple's, B = K1 with NVGMetal). Each file is <job>_<k>_<pixelformat>_<w>x<h>.bin.
Float formats compare with a tolerance (abs 2/255 or rel 1e-3), integer formats and the buffer exactly
(the buffer as float32 with the same tolerance when both words are finite floats).
usage: ws_gpu_diff.py <dirA> <dirB> [out.tsv]   -> one line per job that differs; exit 1 if any does."""
import os, struct, sys, math

# pixel format -> struct code per channel, channels per pixel (None = bytes, exact +-1 for unorm)
FMT = {115: ('e', 4), 125: ('f', 4), 123: ('I', 4), 124: ('i', 4), 252: ('f', 1), 55: ('f', 1), 25: ('e', 1),
       65: ('e', 2), 105: ('f', 2), 0: ('f', None)}
TOL_ABS, TOL_REL = 2 / 255, 1e-3

def close(a, b):
    if a == b: return True
    if isinstance(a, float):
        if math.isnan(a) and math.isnan(b): return True
        if not (math.isfinite(a) and math.isfinite(b)): return False
        return abs(a - b) <= max(TOL_ABS, TOL_REL * max(abs(a), abs(b)))
    return False

def compare(fa, fb, fmt):
    da, db = open(fa, 'rb').read(), open(fb, 'rb').read()
    if len(da) != len(db): return len(da), -1, 'size %d vs %d' % (len(da), len(db))
    code = FMT.get(fmt, (None, None))[0]
    bad, first = 0, ''
    if code is None:   # unorm bytes: +-2 per byte
        for i, (x, y) in enumerate(zip(da, db)):
            if abs(x - y) > 2:
                bad += 1; first = first or 'byte %d: %d vs %d' % (i, x, y)
        return len(da), bad, first
    sz = struct.calcsize(code); n = len(da) // sz
    va, vb = struct.unpack('<%d%s' % (n, code), da[:n * sz]), struct.unpack('<%d%s' % (n, code), db[:n * sz])
    for i, (x, y) in enumerate(zip(va, vb)):
        if not close(x, y):
            if fmt == 0 and (da[i*4:i*4+4] == db[i*4:i*4+4]): continue
            bad += 1; first = first or 'word %d: %r vs %r' % (i, x, y)
    return n, bad, first

def main():
    if len(sys.argv) < 3: print(__doc__); return 2
    A, B = sys.argv[1], sys.argv[2]
    fa, fb = set(os.listdir(A)), set(os.listdir(B))
    jobs = {}
    for f in sorted(fa | fb, key=lambda s: [int(x) if x.isdigit() else x for x in s.replace('.', '_').split('_')]):
        job = int(f.split('_')[0]); fmt = int(f.split('_')[2])
        if f not in fa or f not in fb:
            jobs.setdefault(job, []).append('%s only in %s' % (f, 'A' if f in fa else 'B')); continue
        n, bad, first = compare(os.path.join(A, f), os.path.join(B, f), fmt)
        if bad: jobs.setdefault(job, []).append('%s: %d/%d differ (%s)' % (f, bad, n, first))
    total = len({int(f.split('_')[0]) for f in fa & fb})
    out = open(sys.argv[3], 'w') if len(sys.argv) > 3 else sys.stdout
    for j in sorted(jobs): print('%d\tDIFF\t%s' % (j, '; '.join(jobs[j])), file=out)
    print('ws_gpu_diff: %d jobs in both, %d differ' % (total, len(jobs)), file=sys.stderr)
    return 1 if jobs else 0

if __name__ == '__main__': sys.exit(main())
