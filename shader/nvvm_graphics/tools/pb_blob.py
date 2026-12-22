#!/usr/bin/env python3
"""The proprietary ICD's pipeline binary (620.70.06), as pb2/pb3 showed it: u32 inflated size + one zstd frame holding
  'NVDANVVM' | NVuc (normalized: section pointers as offsets, total size at +0x18) | state block (a copy of the
  driver's shader object, 748 bytes for a compute pipeline here) | descriptors, five serialized objects, the GLVC
  (YAML with hashed keys, record tables, bitcode) and strings.
glcore serializes it at +0xfb99a0 (620.70.06); the state block is copied from the shader object at +0x278.

usage: pb_blob.py split <blob.bin> <out prefix>        -> prefix.raw, prefix.nvuc, prefix.state, prefix.tail
       pb_blob.py pack <raw> <out.bin>                  (u32 size + zstd frame with its content size)
       pb_blob.py build <ucode.nvuc> <state template blob.bin> <x,y,z> <out.bin> [<pad>]
           a compute pipeline binary from an NVuc as GLVCompileNVVMIRToUCode returns it (normalized here) and the state
           block of any compute export, with its local size set and no tail (pb5: the driver runs the NVuc, takes the
           launch size from the state, and needs no GLVC); <pad> zero bytes after the state block (4096 = NVG_S3_PAD, the settled
           S3 format: a tail-less blob without it crashed pipeline creation in 3 of 30 processes, pb16/pb17)"""
import struct
import sys

import zstandard

sys.path.insert(0, __import__('os').path.dirname(__import__('os').path.abspath(__file__)))
import nvuc  # noqa: E402

MAGIC = b'NVDANVVM'
STATE = 748


def inflate(b):
    n = struct.unpack_from('<I', b)[0]
    raw = zstandard.ZstdDecompressor().decompress(b[4:], max_output_size=1 << 26)
    if len(raw) != n or raw[:8] != MAGIC:
        raise SystemExit('not a 620.70.06 pipeline binary')
    return raw


def parts(raw):
    end = 8 + struct.unpack_from('<I', raw, 8 + 0x18)[0]
    return raw[:8], raw[8:end], raw[end:end + STATE], raw[end + STATE:]


def pack(raw):
    return struct.pack('<I', len(raw)) + zstandard.ZstdCompressor(level=3, write_content_size=True).compress(raw)


LOCAL = 0x38          # state: local size x, y, z (u32 each); pb5 y3 showed the launch follows it
TAIL_WORDS = (0x2d0, 0x2d8, 0x2e0)   # state: tail length, record count, YAML length (0 when there is no tail)


def build(uc, template, local, pad=0):
    n, _ = nvuc.normalize(uc)
    _, _, st, _ = parts(inflate(template))
    st = bytearray(st)
    struct.pack_into('<3I', st, LOCAL, *local)
    for o in TAIL_WORDS:
        struct.pack_into('<I', st, o, 0)
    return pack(MAGIC + n + bytes(st) + bytes(pad))


def main():
    a = sys.argv[1:]
    if a[:1] == ['split']:
        raw = inflate(open(a[1], 'rb').read())
        m, n, s, t = parts(raw)
        for ext, v in (('raw', raw), ('nvuc', n), ('state', s), ('tail', t)):
            open(f'{a[2]}.{ext}', 'wb').write(v)
        print(f'NVuc {len(n)}, state {len(s)}, tail {len(t)}')
    elif a[:1] == ['build'] and len(a) in (5, 6):
        open(a[4], 'wb').write(build(open(a[1], 'rb').read(), open(a[2], 'rb').read(), [int(x) for x in a[3].split(',')],
                                     int(a[5]) if len(a) == 6 else 0))
    elif a[:1] == ['pack']:
        open(a[2], 'wb').write(pack(open(a[1], 'rb').read()))
    else:
        raise SystemExit(__doc__)


if __name__ == '__main__':
    main()
