#!/usr/bin/env python3
"""The proprietary ICD's pipeline binary (620.70.06), as pb2/pb3 showed it: u32 inflated size + one zstd frame holding
  'NVDANVVM' | NVuc (normalized: section pointers as offsets, total size at +0x18) | state block (a copy of the
  driver's shader object, 748 bytes for a compute pipeline here) | descriptors, five serialized objects, the GLVC
  (YAML with hashed keys, record tables, bitcode) and strings.
glcore serializes it at +0xfb99a0 (620.70.06); the state block is copied from the shader object at +0x278.

usage: pb_blob.py split <blob.bin> <out prefix>        -> prefix.raw, prefix.nvuc, prefix.state, prefix.tail
       pb_blob.py pack <raw> <out.bin>                  (u32 size + zstd frame with its content size)
       pb_blob.py craft <spec> <out.bin>                (see main: a recipe from parts of exported blobs)"""
import struct
import sys

import zstandard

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


def main():
    a = sys.argv[1:]
    if a[:1] == ['split']:
        raw = inflate(open(a[1], 'rb').read())
        m, n, s, t = parts(raw)
        for ext, v in (('raw', raw), ('nvuc', n), ('state', s), ('tail', t)):
            open(f'{a[2]}.{ext}', 'wb').write(v)
        print(f'NVuc {len(n)}, state {len(s)}, tail {len(t)}')
    elif a[:1] == ['pack']:
        open(a[2], 'wb').write(pack(open(a[1], 'rb').read()))
    else:
        raise SystemExit(__doc__)


if __name__ == '__main__':
    main()
