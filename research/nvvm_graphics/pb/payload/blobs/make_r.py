#!/usr/bin/env python3
"""pb16 blobs: how often does a tail-less blob crash pipeline creation (eglcore +0xc930a1/+0xd4…), and does a GLVC tail
or zstd compression change it? Ten processes of each, one blob per process, all z1's kernel (+200000) under x1's key.
  r0-r9  w2 as is: raw blocks, no tail (crashed once in pb7 as w1 and once in pb15 first in its process)
  c0-c9  z1 as is: compressed by zstandard, no tail (pb6; never crashed)
  t0-t9  raw blocks, z1's NVuc with x1's state words and x1's own GLVC tail (pb5 y1 showed a tail is not used to run)
usage: make_r.py   (needs zstandard)"""
import os, shutil, struct, sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '..', 'tools'))
import pb_blob  # noqa: E402

def raw_frame(inner):
    out = bytearray(struct.pack('<I', len(inner)) + struct.pack('<I', 0xfd2fb528) + b'\xa0' + struct.pack('<I', len(inner)))
    at = 0
    while True:
        n = min(len(inner) - at, 128 * 1024)
        last = at + n == len(inner)
        h = n << 3 | (1 if last else 0)
        out += bytes([h & 0xff, (h >> 8) & 0xff, (h >> 16) & 0xff]) + inner[at:at + n]
        at += n
        if last:
            return bytes(out)

if __name__ == '__main__':
    os.chdir(os.path.dirname(os.path.abspath(__file__)))
    _, uc, _, _ = pb_blob.parts(pb_blob.inflate(open('z1.bin', 'rb').read()))
    mg, _, st, tail = pb_blob.parts(pb_blob.inflate(open('x1.bin', 'rb').read()))
    t = raw_frame(mg + uc + st + tail)
    for i in range(10):
        for p, src in (('r', 'w2.bin'), ('c', 'z1.bin')):
            shutil.copy(src, f'{p}{i}.bin')
            shutil.copy('x1.key', f'{p}{i}.key')
        open(f't{i}.bin', 'wb').write(t)
        shutil.copy('x1.key', f't{i}.key')
