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

# Low 12 bits of the first word: opcode class (reg/imm/const forms share the name). Names from
# public Ampere/Hopper SASS encodings, confirmed where noted against our own sm_120 dumps.
OPS = {0x381: 'LDG', 0x981: 'LDG', 0x386: 'STG', 0x986: 'STG', 0x98e: 'RED', 0x9a8: 'ATOMG', 0x3a8: 'ATOMG',
       0xb82: 'LDC', 0xab9: 'ULDC', 0x919: 'S2R', 0x9c3: 'S2UR', 0x94d: 'EXIT', 0x947: 'BRA', 0x918: 'NOP',
       0x802: 'MOV', 0x202: 'MOV', 0xa02: 'MOV', 0x210: 'IADD3', 0x810: 'IADD3', 0xc10: 'IADD3', 0x224: 'IMAD',
       0x824: 'IMAD', 0xa24: 'IMAD', 0x225: 'IMAD.WIDE', 0x825: 'IMAD.WIDE', 0x221: 'FADD', 0x421: 'FADD',
       0x820: 'FMUL', 0x220: 'FMUL', 0x223: 'FFMA', 0x823: 'FFMA', 0x308: 'MUFU', 0x305: 'I2F', 0x312: 'I2F.64',
       0x311: 'F2I', 0x30c: 'ISETP', 0x20c: 'ISETP', 0x80c: 'ISETP', 0x20b: 'FSETP', 0x80b: 'FSETP',
       0x212: 'LOP3', 0x812: 'LOP3', 0x219: 'SHF', 0x819: 'SHF', 0x3c4: 'REDUX', 0x989: 'SHFL', 0xf89: 'SHFL',
       0x31d: 'BAR', 0xb1d: 'BAR', 0x992: 'MEMBAR', 0x984: 'LDS', 0x988: 'STS', 0x98c: 'ATOMS', 0x3b4: 'IPA',
       0x326: 'IPA', 0xb60: 'TEX', 0x361: 'TEX', 0xb66: 'TLD', 0x366: 'TLD', 0x99a: 'SULD', 0x99d: 'SUST',
       0x9a3: 'SUATOM', 0x941: 'BSYNC', 0x945: 'BSSY', 0x355: 'ST.RT?', 0x36f: 'ST.RT?'}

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
    elif cmd == 'ops':
        c = code(f)
        for i in range(0, len(c), 16):
            lo = int.from_bytes(c[i:i + 8], 'little'); op = lo & 0xfff
            print(f'{i // 16:4d} {lo & 0xffff:04x} {OPS.get(op, "?")}')
    else: raise SystemExit(__doc__)
