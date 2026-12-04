#!/usr/bin/env python3
"""pb5 blobs (README here): what the driver needs besides the NVuc. Built from x1 (= d, air2nvvm's NVuc) and, for
y1, the tail of another shader's export (pb2's pb.comp, research/nvvm_graphics/pb/runs/pb2/a/pb-0.bin on the Mac).
usage: make_y.py <blobs dir> <pb2 a/pb-0.bin>"""
import os
import struct
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '../../../tools'))
import pb_blob as P  # noqa: E402

B = sys.argv[1]
m, n, s, t = P.parts(P.inflate(open(os.path.join(B, 'x1.bin'), 'rb').read()))
_, _, fs, _ = P.parts(P.inflate(open(os.path.join(B, 'x6.bin'), 'rb').read()))
_, _, ps, pt = P.parts(P.inflate(open(sys.argv[2], 'rb').read()))
key = open(os.path.join(B, 'x1.key'), 'rb').read()


def put(st, off, v):
    st = bytearray(st)
    st[off:off + len(v)] = v
    return bytes(st)


def w32(v):
    return struct.pack('<I', v)


out = {
    # the tail (GLVC) of another shader, with that export's tail-describing words 0x2d0..0x2e3
    'y1': m + n + put(s, 0x2d0, ps[0x2d0:0x2e4]) + pt,
    # no tail at all: tail length, record count and YAML length zeroed
    'y2': m + n + put(put(put(s, 0x2d0, w32(0)), 0x2d8, w32(0)), 0x2e0, w32(0)),
    # local size x in the state 32 instead of 64 (does the state drive the launch?)
    'y3': m + n + put(s, 0x38, w32(32)) + t,
    # the driver compile's words 0x50..0x6f (0x100, 2, 7 against air2nvvm's zeros)
    'y4': m + n + put(s, 0x50, fs[0x50:0x70]) + t,
}
for k, raw in out.items():
    open(os.path.join(B, k + '.bin'), 'wb').write(P.pack(raw))
    open(os.path.join(B, k + '.key'), 'wb').write(key)
    print(k, len(raw))
