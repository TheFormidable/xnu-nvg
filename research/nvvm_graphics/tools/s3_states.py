#!/usr/bin/env python3
"""The S3 state block of every exported pipeline binary of a run, as the words that differ from the state nvg_s3 builds
from nothing (native/inproc/nvg_s3_blob.c: nvg_s3_state_compute for a compute stage, with the export's local size and
threadgroup bytes; nvg_s3_state_graphics for the others). The unchecked hash (+0x2a8, 12 bytes) and the tail lengths
(+0x2d0, +0x2d8, +0x2e0) are left out. Standard library only; the exports' zstd frames are inflated by the zstd
command (MacPorts /opt/local/bin, Homebrew, or PATH) or, when it is missing, by the zstandard module.
usage: s3_states.py <dir with <name>-<i>.bin> [out.txt]"""
import glob
import os
import shutil
import struct
import subprocess
import sys

STATE = 748
SKIP = set(range(0x2a8, 0x2b4, 4)) | {0x2d0, 0x2d8, 0x2e0}
STAGES = {1: 'vertex', 2: 'fragment', 5: 'compute', 9: 'mesh', 10: 'task'}


def inflate(frame):
    z = shutil.which('zstd') or next((p for p in ('/opt/local/bin/zstd', '/opt/homebrew/bin/zstd', '/usr/local/bin/zstd')
                                       if os.access(p, os.X_OK)), None)
    if z:
        return subprocess.run([z, '-dcq'], input=frame, stdout=subprocess.PIPE, check=True).stdout
    try:
        import zstandard
    except ImportError:
        raise SystemExit('s3_states.py: no zstd command and no zstandard module (MacPorts: sudo port install zstd)')
    return zstandard.ZstdDecompressor().decompress(frame, max_output_size=1 << 26)


def base(compute, x, y, z, tg):
    s = bytearray(STATE)
    w = lambda o, v: struct.pack_into('<I', s, o, v)   # noqa: E731
    for lo, hi in ((0x7c, 0xf8), (0x108, 0x184), (0x194, 0x210), (0x220, 0x29c)):
        for o in range(lo, hi + 1, 4):
            w(o, 0xffffffff)
    w(0x2d4, 4); w(0x2dc, 2); w(0x2e4, 1); w(0x2e8, 1)
    if compute:
        w(0x34, 0x10000); w(0x38, x); w(0x3c, y); w(0x40, z); w(0x44, tg)
    return s


def main():
    d = sys.argv[1]
    out = []
    for p in sorted(glob.glob(os.path.join(d, '*.bin'))):
        b = open(p, 'rb').read()
        n = struct.unpack_from('<I', b)[0]
        raw = inflate(b[4:])
        if len(raw) != n or raw[:8] != b'NVDANVVM':
            out.append(f'{os.path.basename(p)}: not a 620.70.06 pipeline binary')
            continue
        total = struct.unpack_from('<I', raw, 8 + 0x18)[0]
        stage = struct.unpack_from('<H', raw, 8 + 0x10)[0]
        st = raw[8 + total:8 + total + STATE]
        x, y, z, tg = struct.unpack_from('<4I', st, 0x38)
        ref = base(stage == 5, x, y, z, tg)
        diff = [f'+0x{o:03x}=0x{struct.unpack_from("<I", st, o)[0]:x}' for o in range(0, STATE, 4)
                if o not in SKIP and st[o:o + 4] != ref[o:o + 4]]
        out.append(f'{os.path.basename(p)[:-4]} {STAGES.get(stage, stage)} local {x},{y},{z} tg {tg} nvuc {total}: '
                   + (' '.join(diff) if diff else 'none'))
    text = '\n'.join(out) + '\n'
    if len(sys.argv) > 2:
        open(sys.argv[2], 'w').write(text)
    sys.stdout.write(text)


if __name__ == '__main__':
    main()
