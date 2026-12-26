#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""kdk_macho.py BINARY [--class NAME ...] [--list]

NVGA-A7 (2508c38b:docs/historico/diseno/NVGA-A7-cabeceras-kdk.md): read the C++ vtables of one standalone x86_64 Mach-O from a Kernel Debug Kit
(a kext bundle, MH_KEXT_BUNDLE, or the kernel, MH_EXECUTE), the way kc_vtables.py reads them out of a kernel
collection. A universal (fat) file is read through its x86_64 slice. Only load commands, the symbol table, the
relocation entries and the pointer words of each vtable are read; nothing is executed or disassembled here.

A KDK binary is not yet linked into a collection, so a vtable slot is one of:
  - an external relocation (r_extern) at the slot: the symbol it names (a method of another binary, or
    ___cxa_pure_virtual);
  - a plain pointer word (rebased by a local relocation in a kext, absolute in the kernel): the defined symbol at that
    address in this binary's own symbol table, which in a KDK is complete (not stripped).
"""
import argparse, struct, sys

LC_SEGMENT_64, LC_SYMTAB, LC_DYSYMTAB = 0x19, 0x2, 0xb
MH_EXECUTE, MH_KEXT_BUNDLE = 2, 11
CPU_X86_64 = 0x01000007


class MachO:
    def __init__(self, path):
        self.path = path
        raw = open(path, 'rb').read()
        self.file_bytes = raw
        off, size = 0, len(raw)
        if struct.unpack_from('>I', raw, 0)[0] in (0xcafebabe, 0xcafebabf):   # universal: take the x86_64 slice
            magic, n = struct.unpack_from('>II', raw, 0)
            wide = magic == 0xcafebabf
            for k in range(n):
                if wide:
                    cpu, sub, o, s, al, _ = struct.unpack_from('>iiQQII', raw, 8 + 32 * k)
                else:
                    cpu, sub, o, s, al = struct.unpack_from('>iiIII', raw, 8 + 20 * k)
                if cpu == CPU_X86_64:
                    off, size = o, s
                    break
            else:
                raise SystemExit('%s: universal file without an x86_64 slice' % path)
        d = self.d = raw[off:off + size]
        magic, cpu, _, ftype, ncmds = struct.unpack_from('<IiiII', d, 0)
        if magic != 0xfeedfacf or cpu != CPU_X86_64 or ftype not in (MH_EXECUTE, MH_KEXT_BUNDLE):
            raise SystemExit('%s: not an x86_64 kext bundle or kernel' % path)
        self.filetype = ftype
        self.segs, self.sects = [], []
        self.symbols, self.undef = [], {}      # defined (name, value, n_type); undefined index -> name
        self.sym_by_index = {}
        self.extrel, self.locrel = {}, set()
        p = 32
        dysym = None
        for _ in range(ncmds):
            cmd, cs = struct.unpack_from('<II', d, p)
            if cmd == LC_SEGMENT_64:
                name = d[p + 8:p + 24].rstrip(b'\0').decode()
                vm, vms, fo, fs, _, _, nsects, _ = struct.unpack_from('<QQQQiiII', d, p + 24)
                self.segs.append((name, vm, vms, fo, fs))
                for k in range(nsects):
                    q = p + 72 + 80 * k
                    sect = d[q:q + 16].rstrip(b'\0').decode()
                    addr, ssize, soff = struct.unpack_from('<QQI', d, q + 32)
                    self.sects.append((name, sect, addr, ssize, soff))
            elif cmd == LC_SYMTAB:
                symoff, nsyms, stroff, _ = struct.unpack_from('<IIII', d, p + 8)
                for i in range(nsyms):
                    strx, typ, sect, desc, val = struct.unpack_from('<IBBHQ', d, symoff + 16 * i)
                    e = d.index(b'\0', stroff + strx)
                    name = d[stroff + strx:e].decode(errors='replace')
                    self.sym_by_index[i] = name
                    if typ & 0xe0:   # stabs
                        continue
                    if (typ & 0x0e) == 0:   # N_UNDF
                        self.undef[i] = name
                    elif sect:
                        self.symbols.append((name, val, typ))
            elif cmd == LC_DYSYMTAB:
                dysym = struct.unpack_from('<18I', d, p + 8)
            p += cs
        self.reloc_base = self._reloc_base()
        if dysym:
            extreloff, nextrel, locreloff, nlocrel = dysym[14], dysym[15], dysym[16], dysym[17]
            for k in range(nextrel):
                a, info = struct.unpack_from('<iI', d, extreloff + 8 * k)
                if (info >> 27) & 1:
                    self.extrel[self.reloc_base + a] = self.sym_by_index.get(info & 0xffffff)
            for k in range(nlocrel):
                a, info = struct.unpack_from('<iI', d, locreloff + 8 * k)
                self.locrel.add(self.reloc_base + a)
        self.by_addr = {}
        for n, v, t in self.symbols:
            self.by_addr.setdefault(v, n)
        self.base = min(vm for n, vm, vms, fo, fs in self.segs if n != '__PAGEZERO')

    def _reloc_base(self):
        """Relocation addresses count from the first segment's address. dyld's x86_64 rule (first writable segment)
        applies to split-segment images only (MH_SPLIT_SEGS); kext bundles are not, and the kernel has no external
        relocations. Checked: every external relocation of a KDK kext then falls inside one of its sections."""
        return min(vm for n, vm, vms, fo, fs in self.segs if n != '__PAGEZERO')

    def fo(self, vm):
        for n, v, vs, f, fs in self.segs:
            if v <= vm < v + min(vs, fs):
                return f + vm - v
        return None

    def section_of(self, vm):
        for seg, sect, a, s, o in self.sects:
            if a <= vm < a + s:
                return '%s,%s' % (seg, sect)
        return None

    def entry_symbols(self, bundle=None):
        return [(n, v) for n, v, t in self.symbols]

    def exported(self):
        """Defined symbol -> whether it is external (N_EXT): what another kext may link against."""
        return {n: bool(t & 1) for n, v, t in self.symbols}

    def all_symbols(self):
        return self.by_addr

    def word(self, vm):
        o = self.fo(vm)
        return None if o is None else struct.unpack_from('<Q', self.d, o)[0]

    def target(self, vm):
        """(name, address) a pointer word at vm resolves to: an external relocation's symbol, else the defined
        symbol at the word's value."""
        if vm in self.extrel:
            return self.extrel[vm], None
        w = self.word(vm)
        if not w:
            return None, None
        return self.by_addr.get(w), w

    def got_target(self, vm):
        return self.target(vm)[0]


def vtables(m, classes=None):
    """class (mangled length + name, as in __ZTV) -> slots [{'slot', 'addr', 'name'}], in slot order."""
    ordered = sorted({v for n, v, t in m.symbols})
    import bisect
    out = {}
    for n, v, t in m.symbols:
        if not n.startswith('__ZTV'):
            continue
        cls = n[5:]
        if classes and not any(cls.endswith(c) and cls[:len(cls) - len(c)].isdigit() for c in classes):
            continue
        k = bisect.bisect_right(ordered, v)
        nxt = ordered[k] if k < len(ordered) else v + 8 * 4096
        slots = []
        vm = v + 16   # offset-to-top and RTTI first
        while vm < nxt:
            name, addr = m.target(vm)
            if name is None and addr is None:
                break
            slots.append({'slot': len(slots), 'addr': hex(addr) if addr else None, 'name': name})
            vm += 8
        out[cls] = slots
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('binary')
    ap.add_argument('--class', dest='classes', action='append')
    ap.add_argument('--list', action='store_true')
    a = ap.parse_args()
    m = MachO(a.binary)
    print('filetype %d, %d defined symbols, %d undefined, %d external relocations, %d local, reloc base %#x' %
          (m.filetype, len(m.symbols), len(m.undef), len(m.extrel), len(m.locrel), m.reloc_base))
    vt = vtables(m, a.classes)
    for cls, slots in sorted(vt.items()):
        print('%s: %d slots, %d named' % (cls, len(slots), sum(1 for s in slots if s['name'])))
        if a.list:
            for s in slots:
                print('   %4d %s' % (s['slot'], s['name'] or s['addr']))


if __name__ == '__main__':
    main()
