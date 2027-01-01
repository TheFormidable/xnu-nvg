#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Clases, métodos y protocolos Objective-C de un framework dentro de la caché x86_64 de macOS, sin ejecutar nada.

uso: metal_cache.py DIR_CACHÉ SALIDA.json [RUTA_IMAGEN]     (por defecto, Metal.framework)
     metal_cache.py --comparar A.json B.json                 lo que B añade y quita respecto de A

DIR_CACHÉ tiene dyld_shared_cache_x86_64 (o x86_64h, la única en un Mac con AVX2) y sus partes: en un Mac, /System/Volumes/Preboot/Cryptexes/OS/System/Library/dyld.
Sirve para saber qué le pide a un controlador de Metal una versión de macOS que no está arrancada.
"""
import glob, json, mmap, os, struct, sys

METAL = '/System/Library/Frameworks/Metal.framework/Versions/A/Metal'


class Cache:
    def __init__(self, d):
        self.maps = []
        base = os.path.join(d, 'dyld_shared_cache_x86_64')
        if not os.path.exists(base):
            base += 'h'
        for p in [base] + sorted(x for x in glob.glob(base + '.*') if x.rsplit('.', 1)[1].isdigit()):
            m = mmap.mmap(os.open(p, os.O_RDONLY), 0, access=mmap.ACCESS_READ)
            off, n = struct.unpack_from('<II', m, 0x10)
            for i in range(n):
                addr, size, fo = struct.unpack_from('<QQQ', m, off + 32 * i)
                self.maps.append((addr, size, fo, m))
            if p == base:
                self.h = m
            off, n = struct.unpack_from('<II', m, 0x138)     # los punteros en disco llevan la cadena de dyld en medio
            for i in range(n):
                so, size = struct.unpack_from('<QQ', m, off + 56 * i + 24)
                if size and struct.unpack_from('<I', m, so)[0] == 2:
                    self.delta, self.suma = struct.unpack_from('<QQ', m, so + 24)
        self.base = self.maps[0][0]
        opts, = struct.unpack_from('<Q', self.h, 0x1d0)
        self.selbase = self.base + self.q(self.base + opts + 8 + 5 * 8)

    def at(self, a):
        for addr, size, fo, m in self.maps:
            if addr <= a < addr + size:
                return m, fo + a - addr
        raise ValueError('dirección %#x fuera de la caché' % a)

    def q(self, a): m, o = self.at(a); return struct.unpack_from('<Q', m, o)[0]
    def puntero(self, v):
        v &= ~self.delta
        return v + self.suma if v else 0

    def p(self, a): return self.puntero(self.q(a))
    def i(self, a): m, o = self.at(a); return struct.unpack_from('<i', m, o)[0]
    def u(self, a): m, o = self.at(a); return struct.unpack_from('<I', m, o)[0]

    def s(self, a):
        m, o = self.at(a)
        return m[o:m.find(b'\0', o)].decode(errors='replace')

    def image(self, path):
        off, n = struct.unpack_from('<II', self.h, 0x1c0)
        for i in range(n):
            addr, _, _, po, _ = struct.unpack_from('<QQQII', self.h, off + 32 * i)
            if self.h[po:self.h.find(b'\0', po)].decode() == path:
                return addr
        raise SystemExit('la caché no tiene %s' % path)

    def sections(self, mh):
        out, a = {}, mh + 32
        for _ in range(self.u(mh + 16)):
            if self.u(a) == 0x19:
                for k in range(self.u(a + 64)):
                    q = a + 72 + 80 * k
                    m, o = self.at(q)
                    out[m[o:o + 16].rstrip(b'\0').decode()] = (self.q(q + 32), self.q(q + 40))
            a += self.u(a + 4)
        return out

    def methods(self, raw):
        raw = self.puntero(raw)
        if not raw:
            return []
        return self.lista(raw)

    def lista(self, raw):
        if raw & 1:                                  # lista de listas: la de la clase y las de categorías de otras imágenes
            a, out = raw & ~1, []
            size, n = self.u(a), self.u(a + 4)
            for k in range(n):
                e = a + 8 + size * k
                v = self.q(e)
                o = v >> 16
                out += self.lista(e + (o - (1 << 48) if o >> 47 else o))
            return out
        a = raw
        flags, n = self.u(a), self.u(a + 4)
        size, out = flags & 0xfffc, []
        for k in range(n):
            e = a + 8 + size * k
            if flags & 0x80000000:                   # relativa; en la caché el nombre cuelga de la base de selectores
                out.append(self.s(self.selbase + self.i(e)) if flags & 0x40000000 else self.s(self.p(e + self.i(e))))
            else:
                out.append(self.s(self.p(e)))
        return out

    def clase(self, c):
        ro = self.p(c + 32) & ~7
        return self.s(self.p(ro + 24)), self.methods(self.q(ro + 32))


def leer(d, path):
    c = Cache(d)
    sec = c.sections(c.image(path))
    out = {'imagen': path, 'clases': {}, 'protocolos': {}}
    a, n = sec['__objc_classlist']
    for k in range(0, n, 8):
        cl = c.p(a + k)
        name, ms = c.clase(cl)
        sup = c.p(cl + 8)
        out['clases'][name] = {'super': c.clase(sup)[0] if sup else None, 'metodos': sorted(set(ms)),
                               'de_clase': sorted(set(c.clase(c.p(cl))[1]))}
    a, n = sec['__objc_protolist']
    for k in range(0, n, 8):
        p = c.p(a + k)
        padres, lst = [], c.p(p + 16)
        if lst:
            padres = [c.s(c.p(c.p(lst + 8 + 8 * j) + 8)) for j in range(c.q(lst))]
        out['protocolos'][c.s(c.p(p + 8))] = {'padres': padres, 'obligatorios': sorted(c.methods(c.q(p + 24))),
                                              'opcionales': sorted(c.methods(c.q(p + 40)))}
    return out


def comparar(a, b):
    for que, listas in (('clases', ('metodos', 'de_clase')), ('protocolos', ('obligatorios', 'opcionales'))):
        x, y = a[que], b[que]
        print('## %s: %d -> %d' % (que, len(x), len(y)))
        for n in sorted(set(x) - set(y)): print('- %s' % n)
        for n in sorted(set(y) - set(x)): print('+ %s' % n)
        for n in sorted(set(x) & set(y)):
            if que == 'clases' and x[n]['super'] != y[n]['super']:
                print('! %s: hereda de %s, antes de %s' % (n, y[n]['super'], x[n]['super']))
            for l in listas:
                for s in sorted(set(x[n][l]) - set(y[n][l])): print('- %s %s (%s)' % (n, s, l))
                for s in sorted(set(y[n][l]) - set(x[n][l])): print('+ %s %s (%s)' % (n, s, l))


if __name__ == '__main__':
    if len(sys.argv) == 4 and sys.argv[1] == '--comparar':
        comparar(*(json.load(open(f)) for f in sys.argv[2:]))
    elif len(sys.argv) in (3, 4):
        r = leer(sys.argv[1], sys.argv[3] if len(sys.argv) == 4 else METAL)
        json.dump(r, open(sys.argv[2], 'w'), indent=0, sort_keys=True)
        print('%d clases, %d protocolos' % (len(r['clases']), len(r['protocolos'])))
    else:
        sys.exit(__doc__)
