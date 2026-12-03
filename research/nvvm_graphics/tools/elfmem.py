"""Static, read-only view of an ELF shared object: vaddr reads with RELATIVE/symbolic
relocations applied. Never executes anything."""
import struct, sys
from elftools.elf.elffile import ELFFile
from elftools.elf.relocation import RelocationSection

class Img:
    def __init__(self, path):
        self.f = open(path, 'rb')
        self.e = ELFFile(self.f)
        self.segs = [(s['p_vaddr'], s['p_memsz'], s['p_offset'], s['p_filesz'])
                     for s in self.e.iter_segments() if s['p_type'] == 'PT_LOAD']
        self.rel = {}   # vaddr -> value (RELATIVE addend) or ('sym', name)
        dynsym = self.e.get_section_by_name('.dynsym')
        for sec in self.e.iter_sections():
            if isinstance(sec, RelocationSection):
                for r in sec.iter_relocations():
                    t = r['r_info_type']
                    if t == 8:  # R_X86_64_RELATIVE
                        self.rel[r['r_offset']] = r['r_addend']
                    elif t in (1, 6, 7):  # 64, GLOB_DAT, JUMP_SLOT
                        s = dynsym.get_symbol(r['r_info_sym'])
                        self.rel[r['r_offset']] = ('sym', s.name)
        self.syms = {}
        for s in dynsym.iter_symbols():
            if s['st_value']:
                self.syms[s['st_value']] = s.name
        self.byname = {v: k for k, v in self.syms.items()}

    def off(self, va):
        for v, m, o, fs in self.segs:
            if v <= va < v + fs:
                return o + va - v
        return None

    def read(self, va, n):
        o = self.off(va)
        if o is None:
            return b'\0' * n
        self.f.seek(o)
        return self.f.read(n)

    def q(self, va):
        if va in self.rel:
            return self.rel[va]
        return struct.unpack('<Q', self.read(va, 8))[0]

    def cstr(self, va, maxn=512):
        b = self.read(va, maxn)
        return b.split(b'\0', 1)[0].decode('latin1')
