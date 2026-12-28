#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""check_data_addends.py KEXT_BINARY

A pointer stored in a kext's data to "symbol + N", with the symbol in another kernel collection, loses the N when the
auxiliary collection is built: the layout guard once read every family vtable 16 bytes early that way. Add the offset in
code instead. Exit status 1 when the binary has such a pointer.
"""
import struct
import sys


def main(path):
    d = open(path, 'rb').read()
    ncmds = struct.unpack_from('<I', d, 16)[0]
    p, secs, sym, dys = 32, [], None, None
    for _ in range(ncmds):
        cmd, size = struct.unpack_from('<II', d, p)
        if cmd == 0x19:          # LC_SEGMENT_64
            for i in range(struct.unpack_from('<I', d, p + 64)[0]):
                q = p + 72 + 80 * i
                addr, length = struct.unpack_from('<QQ', d, q + 32)
                secs.append((addr, length, struct.unpack_from('<I', d, q + 48)[0]))
        elif cmd == 2:           # LC_SYMTAB
            sym = struct.unpack_from('<IIII', d, p + 8)
        elif cmd == 0xb:         # LC_DYSYMTAB
            dys = struct.unpack_from('<18I', d, p + 8)
        p += size
    if not sym or not dys:
        raise SystemExit('%s: no symbol table' % path)
    extoff, n = dys[14], dys[15]
    bad = []
    for i in range(n):
        addr, info = struct.unpack_from('<iI', d, extoff + 8 * i)
        if info >> 28 != 0 or (info >> 25) & 3 != 3:    # only 8-byte X86_64_RELOC_UNSIGNED
            continue
        for va, length, off in secs:
            if va <= addr < va + length:
                add = struct.unpack_from('<q', d, off + addr - va)[0]
                if add:
                    strx = struct.unpack_from('<I', d, sym[0] + 16 * (info & 0xffffff))[0]
                    end = d.index(b'\0', sym[2] + strx)
                    bad.append('%s+0x%x at 0x%x' % (d[sym[2] + strx:end].decode(), add, addr))
                break
    print('\n'.join(bad) if bad else 'none of %d external relocations has an addend in data' % n)
    return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1]))
