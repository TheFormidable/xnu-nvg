#!/usr/bin/env python3
"""NVuc ucode container (gpucomp 620.70.06 GLVCompileNVVMIRToUCode result) reader.

Observed layout (in-memory form returned in res+0x00 / res+0x38[0]):
  0x00 'NVuc' | u32 version(1) | u16 nSections | u16 0x10 | u16 0x10 | u16 0xf0 | u16 2 | u16 shaderType
  0x18 u32 totalSize | u32 0
  0x20 nSections x 32-byte records { u32 kind, u32 size, u64 ptr, u64 aux0, u64 aux1 }
  ptr is an absolute in-process address of the section data (inside the same blob); `normalize`
  rewrites it to a blob offset so hashes are comparable across processes.
  kind 1 = machine code (128-bit Blackwell instructions); other kinds hold headers/metadata/strings.
usage: nvuc.py info <f> | nvuc.py norm <f> <out> | nvuc.py code <f> <out>
"""
import struct, sys, hashlib

def parse(b):
    if b[:4] != b'NVuc': raise SystemExit('not NVuc')
    ver = struct.unpack_from('<I', b, 4)[0]
    n = struct.unpack_from('<H', b, 8)[0]
    total = struct.unpack_from('<I', b, 0x18)[0]
    recs = [struct.unpack_from('<IIQQQ', b, 0x20 + 0x20 * i) for i in range(n)]
    ptrs = [r[2] for r in recs if r[2]]
    base = (min(ptrs) - (0x20 + 0x20 * n)) if ptrs else 0
    secs = [dict(kind=k, size=s, off=(p - base if p else None), aux=(a0, a1)) for k, s, p, a0, a1 in recs]
    return dict(version=ver, sections=secs, total=total, shader_type=struct.unpack_from('<H', b, 0x12)[0]), base

def normalize(b):
    info, base = parse(b); b = bytearray(b)
    for i, s in enumerate(info['sections']):
        struct.pack_into('<Q', b, 0x20 + 0x20 * i + 8, s['off'] or 0)
    return bytes(b), info

def code(b):
    info, _ = parse(b)
    return b''.join(b[s['off']:s['off'] + s['size']] for s in info['sections'] if s['kind'] == 1 and s['off'] is not None)

if __name__ == '__main__':
    cmd, f = sys.argv[1], open(sys.argv[2], 'rb').read()
    if cmd == 'info':
        nb, info = normalize(f); c = code(f)
        info['sha256_norm'] = hashlib.sha256(nb).hexdigest(); info['code_bytes'] = len(c); info['instructions'] = len(c) // 16
        print(info)
    elif cmd == 'norm': open(sys.argv[3], 'wb').write(normalize(f)[0])
    elif cmd == 'code': open(sys.argv[3], 'wb').write(code(f))
    else: raise SystemExit(__doc__)
