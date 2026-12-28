#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""kc_vtables.py KC [--entry BUNDLE_ID] [--class NAME ...] [--json OUT] [--list]

NVGA-D2 (2508c38b:docs/historico/diseno/NVGA-0-contrato-y-diseno.md §2.4): read the C++ vtables of one kext inside an x86_64 macOS
kernel collection (MH_FILESET: BootKernelExtensions.kc, SystemKernelExtensions.kc), as interoperability data: slot
index -> the method's mangled name when the collection still names it, else its address. No code is disassembled;
only the symbol tables and the pointer words of each vtable are read.

Pointer words use chained-fixup format 11 (DYLD_CHAINED_PTR_X86_64_KERNEL_CACHE): target (30 bits, offset from the
base of the collection at that cache level), cacheLevel (2), diversity (16), addrDiv (1), key (2), next (12), isAuth (1).
A slot that points into another collection (cacheLevel != the one being read) is reported as such: its name is the
other collection's, which this tool resolves when that collection is given with --other LEVEL=PATH.
"""
import argparse, json, struct, sys

LC_SEGMENT_64, LC_SYMTAB, LC_FILESET_ENTRY, LC_DYLD_CHAINED_FIXUPS = 0x19, 0x2, 0x80000035, 0x80000034


class KC:
    def __init__(self, path):
        self.path = path
        self.d = open(path, 'rb').read()
        d = self.d
        magic, cpu, _, ftype, ncmds = struct.unpack_from('<IiiII', d, 0)
        if magic != 0xfeedfacf or cpu != 0x01000007 or ftype != 12:
            raise SystemExit('%s: not an x86_64 MH_FILESET kernel collection' % path)
        self.segs, self.entries = [], []
        p = 32
        for _ in range(ncmds):
            cmd, cs = struct.unpack_from('<II', d, p)
            if cmd == LC_SEGMENT_64:
                name = d[p + 8:p + 24].rstrip(b'\0').decode()
                vm, vms, fo, fs = struct.unpack_from('<QQQQ', d, p + 24)
                self.segs.append((name, vm, vms, fo, fs))
            elif cmd == LC_FILESET_ENTRY:
                vm, fo, eid = struct.unpack_from('<QQI', d, p + 8)
                self.entries.append((d[p + eid:d.index(b'\0', p + eid)].decode(), vm, fo))
            elif cmd == LC_DYLD_CHAINED_FIXUPS:
                self.fixups = struct.unpack_from('<II', d, p + 8)
            p += cs
        self.base = min(vm for n, vm, vms, fo, fs in self.segs)   # targets count from the lowest segment (__HIB in the boot KC)
        self.pointer_format = self._pointer_format()

    def _pointer_format(self):
        if not hasattr(self, 'fixups'):
            return None
        off, _ = self.fixups
        d = self.d
        _, starts_off = struct.unpack_from('<II', d, off)
        si = off + starts_off
        nsegs = struct.unpack_from('<I', d, si)[0]
        for i in range(nsegs):
            so = struct.unpack_from('<I', d, si + 4 + 4 * i)[0]
            if so:
                return struct.unpack_from('<H', d, si + so + 6)[0]   # dyld_chained_starts_in_segment.pointer_format
        return None

    def fo(self, vm):
        for n, v, vs, f, fs in self.segs:
            if v <= vm < v + min(vs, fs):
                return f + vm - v
        return None

    def entry_symbols(self, bundle, exported=False):
        """(name, value) of every symbol of one fileset entry, from that entry's own LC_SYMTAB; exported: only those
        another collection can link against (N_EXT, not private extern)."""
        for name, vm, fo in self.entries:
            if name != bundle:
                continue
            d = self.d
            ncmds = struct.unpack_from('<I', d, fo + 16)[0]
            p = fo + 32
            for _ in range(ncmds):
                cmd, cs = struct.unpack_from('<II', d, p)
                if cmd == LC_SYMTAB:
                    symoff, nsyms, stroff, _ = struct.unpack_from('<IIII', d, p + 8)
                    out = []
                    for i in range(nsyms):
                        strx, typ, sect, desc, val = struct.unpack_from('<IBBHQ', d, symoff + 16 * i)
                        if typ & 0xe0 or not sect:   # stabs, or undefined
                            continue
                        if exported and (not typ & 0x01 or typ & 0x10):
                            continue
                        e = d.index(b'\0', stroff + strx)
                        out.append((d[stroff + strx:e].decode(errors='replace'), val))
                    return out
                p += cs
        raise SystemExit('%s: no fileset entry %s' % (self.path, bundle))

    def all_symbols(self):
        """Every defined symbol of every entry: address -> name (first wins)."""
        names = {}
        for bundle, _, _ in self.entries:
            try:
                for n, v in self.entry_symbols(bundle):
                    names.setdefault(v, n)
            except SystemExit:
                pass
        return names

    def slot(self, vm):
        o = self.fo(vm)
        if o is None:
            return None
        raw = struct.unpack_from('<Q', self.d, o)[0]
        if raw >> 40 == 0xffffff:   # already an absolute kernel address (the kernel's own data in the boot KC)
            return {'raw': raw, 'target_off': raw - self.base, 'level': None, 'auth': 0, 'absolute': True}
        if self.pointer_format == 11:
            target = raw & 0x3fffffff
            level = (raw >> 30) & 3
            is_auth = raw >> 63
            return {'raw': raw, 'target_off': target, 'level': level, 'auth': is_auth}
        return {'raw': raw, 'target_off': None, 'level': None, 'auth': 0}


def vtables(kc, bundle, classes=None, others=None, level=0):
    syms = kc.entry_symbols(bundle)
    names = kc.all_symbols()
    other_names = {lv: (k, k.all_symbols()) for lv, k in (others or {}).items()}
    ordered = sorted(v for n, v in syms)
    out = {}
    for n, v in syms:
        if not n.startswith('__ZTV'):
            continue
        cls = n[5:]
        if classes and not any(cls.endswith(c) and cls[:len(cls) - len(c)].isdigit() for c in classes):
            continue
        nxt = next((x for x in ordered if x > v), v + 8 * 2048)
        slots = []
        vm = v + 16   # offset-to-top and RTTI first
        while vm < nxt:
            s = kc.slot(vm)
            if s is None or s['raw'] == 0:
                break
            if s['target_off'] is not None:
                if s['level'] == level or s.get('absolute'):
                    tgt = kc.base + s['target_off']
                    name = names.get(tgt)
                else:
                    k, nm = other_names.get(s['level'], (None, {}))
                    tgt = (k.base + s['target_off']) if k else None
                    name = nm.get(tgt) if k else None
            else:
                tgt, name = s['raw'], names.get(s['raw'])
            slots.append({'slot': len(slots), 'addr': hex(tgt) if tgt is not None else None,
                          'level': s['level'], 'name': name})
            vm += 8
        out[cls] = slots
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('kc')
    ap.add_argument('--entry')
    ap.add_argument('--class', dest='classes', action='append')
    ap.add_argument('--other', action='append', default=[], help='LEVEL=PATH of a collection this one points into')
    ap.add_argument('--level', type=int, default=0, help='cache level of the collection being read')
    ap.add_argument('--json')
    ap.add_argument('--list', action='store_true')
    a = ap.parse_args()
    kc = KC(a.kc)
    if a.list or not a.entry:
        print('pointer_format', kc.pointer_format, 'base', hex(kc.base), 'entries', len(kc.entries))
        for n, vm, fo in kc.entries:
            print(hex(vm), n)
        return
    others = {}
    for o in a.other:
        lv, path = o.split('=', 1)
        others[int(lv)] = KC(path)
    vt = vtables(kc, a.entry, a.classes, others, a.level)
    if a.json:
        json.dump({'kc': a.kc, 'entry': a.entry, 'pointer_format': kc.pointer_format, 'vtables': vt},
                  open(a.json, 'w'), indent=1)
    for cls, slots in sorted(vt.items()):
        named = sum(1 for s in slots if s['name'])
        print('%s: %d slots, %d named' % (cls, len(slots), named))


if __name__ == '__main__':
    main()
