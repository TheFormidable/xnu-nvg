#!/usr/bin/env python3
"""Inventario de la API Metal que importa y referencia un Mach-O (solo biblioteca estándar de python3).

uso: macho_metal.py <mapa_sdk.json> <salida.json> <etiqueta>=<Mach-O> [<etiqueta>=<Mach-O> ...]

Para cada Mach-O (fino o universal; se leen todas las arquitecturas) saca, por arquitectura:
  - símbolos indefinidos (LC_SYMTAB, N_EXT y N_UNDF): clases _OBJC_CLASS_$_MTL*/MTK*/CAMetal*/MTLFX*/MPS* y
    funciones C _MTL*/_MTK*/_MPS* (MTLCreateSystemDefaultDevice, MTLCopyAllDevices, ...);
  - selectores realmente referenciados: cada puntero de __objc_selrefs (__DATA, __DATA_CONST o __AUTH_CONST) se
    resuelve a su cadena de __objc_methname. El puntero es una dirección ya reubicada (LC_DYLD_INFO) o una entrada de
    chained fixups (LC_DYLD_CHAINED_FIXUPS): rebase DYLD_CHAINED_PTR_64 (formato 2, destino = dirección de 36 bits),
    DYLD_CHAINED_PTR_64_OFFSET (6, destino = offset desde la base de la imagen) o arm64e (1, 9, 12; rebase sin
    autenticar: 43 bits; autenticado: 32 bits de offset). Un puntero que no cae en __objc_methname se cuenta aparte;
  - como respaldo, todas las cadenas de __objc_methname (incluye los métodos que define el propio binario);
  - cadenas de __cstring/__objc_classname con nombre de clase o protocolo Metal (NSClassFromString, @protocol, ...).
Los selectores referenciados se cruzan con el mapa del SDK (sdk_metal_map.py): selector -> protocolos/clases Metal,
y se marcan ambiguos los que también declaran frameworks que no son Metal (length, count, setLabel:, ...).
"""
import json
import re
import struct
import sys

CPU = {7: 'i386', 0x01000007: 'x86_64', 12: 'arm', 0x0100000C: 'arm64', 0x0200000C: 'arm64_32'}
PREF_CLASE = re.compile(r'^(MTLFX|MTL|MTK|CAMetal|MPS)')
LC_SEGMENT_64, LC_SYMTAB, LC_DYLD_CHAINED_FIXUPS = 0x19, 0x2, 0x80000034


class MachO:
    def __init__(self, d):
        self.d = d
        magic = struct.unpack_from('<I', d, 0)[0]
        if magic != 0xFEEDFACF:
            raise ValueError('no es un Mach-O de 64 bits')
        self.cpu, _, _, ncmds, _, _ = struct.unpack_from('<iiIIII', d, 4)
        self.secs, self.segs, self.symtab, self.chained = [], [], None, None
        o = 32
        for _ in range(ncmds):
            cmd, size = struct.unpack_from('<II', d, o)
            if cmd == LC_SEGMENT_64:
                segname = d[o + 8:o + 24].rstrip(b'\0').decode()
                vmaddr, vmsize, fileoff, filesize = struct.unpack_from('<QQQQ', d, o + 24)
                nsects = struct.unpack_from('<I', d, o + 64)[0]
                self.segs.append((segname, vmaddr, vmsize, fileoff, filesize))
                for i in range(nsects):
                    s = o + 72 + 80 * i
                    sect = d[s:s + 16].rstrip(b'\0').decode()
                    seg = d[s + 16:s + 32].rstrip(b'\0').decode()
                    addr, ssize, off = struct.unpack_from('<QQI', d, s + 32)
                    self.secs.append((seg, sect, addr, ssize, off))
            elif cmd == LC_SYMTAB:
                self.symtab = struct.unpack_from('<IIII', d, o + 8)
            elif cmd == LC_DYLD_CHAINED_FIXUPS:
                self.chained = struct.unpack_from('<II', d, o + 8)
            o += size
        self.base = next((v for n, v, _, _, _ in self.segs if n == '__TEXT'), 0)

    def sec(self, name, segs=None):
        return [s for s in self.secs if s[1] == name and (segs is None or s[0] in segs)]

    def cadenas(self, name):
        out = {}
        for seg, sect, addr, size, off in self.sec(name):
            blob = self.d[off:off + size]
            p = 0
            for parte in blob.split(b'\0'):
                if parte:
                    out[addr + p] = parte.decode('utf-8', 'replace')
                p += len(parte) + 1
        return out

    def formato_chained(self):
        """Formato de puntero de cada segmento (por índice de segmento), o {} sin chained fixups."""
        if not self.chained:
            return {}
        off = self.chained[0]
        starts = off + struct.unpack_from('<I', self.d, off + 4)[0]
        n = struct.unpack_from('<I', self.d, starts)[0]
        out = {}
        for i in range(n):
            so = struct.unpack_from('<I', self.d, starts + 4 + 4 * i)[0]
            if so:
                out[i] = struct.unpack_from('<H', self.d, starts + so + 8)[0]
        return out

    def resolver(self, v, fmt):
        """Destino (dirección virtual) de un puntero de rebase, o None si es un bind."""
        if fmt is None:
            return v
        if fmt in (2, 6):
            if v >> 63:
                return None
            t = v & 0xFFFFFFFFF
            return t if fmt == 2 else self.base + t
        if fmt in (1, 9, 12):
            auth, bind = v >> 63, (v >> 62) & 1
            if bind:
                return None
            return self.base + (v & 0xFFFFFFFF) if auth else (v & 0x7FFFFFFFFFF)
        return v & 0xFFFFFFFFF

    def selrefs(self):
        nombres = self.cadenas('__objc_methname')
        fmts = self.formato_chained()
        refs, perdidos = [], 0
        for seg, sect, addr, size, off in self.sec('__objc_selrefs'):
            idx = next(i for i, s in enumerate(self.segs) if s[0] == seg)
            fmt = fmts.get(idx) if fmts else None
            for k in range(0, size, 8):
                v = struct.unpack_from('<Q', self.d, off + k)[0]
                t = self.resolver(v, fmt)
                if t is not None and t not in nombres and fmt is not None:
                    t2 = (v & 0xFFFFFFFFF) + self.base
                    t = t2 if t2 in nombres else t
                if t in nombres:
                    refs.append(nombres[t])
                else:
                    perdidos += 1
        return refs, perdidos, sorted(set(nombres.values()))

    def indefinidos(self):
        if not self.symtab:
            return []
        symoff, nsyms, stroff, _ = self.symtab
        out = []
        for i in range(nsyms):
            strx, ntype, sect, desc, val = struct.unpack_from('<IBBhQ', self.d, symoff + 16 * i)
            if ntype & 0x0E == 0 and ntype & 1 and not ntype & 0xE0:
                e = self.d.index(b'\0', stroff + strx)
                out.append(self.d[stroff + strx:e].decode('utf-8', 'replace'))
        return out


def rebanadas(d):
    m = struct.unpack_from('>I', d, 0)[0]
    if m in (0xCAFEBABE, 0xCAFEBABF):
        n = struct.unpack_from('>I', d, 4)[0]
        ancho = 32 if m == 0xCAFEBABF else 20
        for i in range(n):
            if m == 0xCAFEBABE:
                cpu, _, off, size, _ = struct.unpack_from('>iiIII', d, 8 + ancho * i)
            else:
                cpu, _, off, size, _, _ = struct.unpack_from('>iiQQII', d, 8 + ancho * i)
            yield CPU.get(cpu & 0xFFFFFFFF, hex(cpu)), d[off:off + size]
    else:
        mo = MachO(d)
        yield CPU.get(mo.cpu & 0xFFFFFFFF, hex(mo.cpu)), d


def analizar(d, mapa):
    sel_metal = mapa['selectores']
    ajenos = set(mapa['ajenos'])
    nombres_metal = set(mapa['tipos'])
    res = {}
    for arch, sl in rebanadas(d):
        mo = MachO(sl)
        und = mo.indefinidos()
        clases = sorted({s[len('_OBJC_CLASS_$_'):] for s in und if s.startswith('_OBJC_CLASS_$_')
                         and PREF_CLASE.match(s[len('_OBJC_CLASS_$_'):])})
        funcs = sorted({s[1:] for s in und if re.match(r'^_(MTL|MTK|MPS|CAMetal)\w*$', s) and not s.startswith('_MTL_')
                        and not s.startswith('_OBJC')})
        refs, perdidos, metodos = mo.selrefs()
        refset = sorted(set(refs))
        cad = list(mo.cadenas('__cstring').values()) + list(mo.cadenas('__objc_classname').values())
        cad_metal = sorted({c for c in cad if c in nombres_metal})
        metal, ambiguos = {}, {}
        for s in refset:
            if s in sel_metal:
                (ambiguos if s in ajenos else metal)[s] = sel_metal[s]
        res[arch] = {
            'clases_importadas': clases,
            'funciones_c': funcs,
            'selrefs_total': len(refs), 'selrefs_distintos': len(refset), 'selrefs_sin_resolver': perdidos,
            'methname_total': len(metodos),
            'methname_metal_no_referenciados': sorted(s for s in metodos if s in sel_metal and s not in refset
                                                      and s not in ajenos),
            'cadenas_tipo_metal': cad_metal,
            'selectores_metal': metal,
            'selectores_ambiguos': ambiguos,
            'chained_fixups': bool(mo.chained),
        }
    return res


def main():
    a = sys.argv[1:]
    if len(a) < 3:
        raise SystemExit(__doc__)
    mapa = json.load(open(a[0]))
    out = {}
    for arg in a[2:]:
        et, ruta = arg.split('=', 1)
        out[et] = analizar(open(ruta, 'rb').read(), mapa)
        for arch, r in out[et].items():
            print(f"{et} {arch}: clases {len(r['clases_importadas'])}, funciones C {len(r['funciones_c'])}, "
                  f"selrefs {r['selrefs_distintos']} (sin resolver {r['selrefs_sin_resolver']}), "
                  f"Metal {len(r['selectores_metal'])} + ambiguos {len(r['selectores_ambiguos'])}")
    json.dump(out, open(a[1], 'w'), indent=1, ensure_ascii=False, sort_keys=True)


if __name__ == '__main__':
    main()
