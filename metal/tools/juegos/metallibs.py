#!/usr/bin/env python3
"""Busca bibliotecas Metal (firma "MTLB") dentro de ficheros cualesquiera, las recorta y lista sus funciones.

uso: metallibs.py <dir de salida> <etiqueta>=<ruta> [<etiqueta>=<ruta> ...]

Cada ruta (fichero o carpeta, recorrida entera) se lee en trozos. En cada aparición de "MTLB" se valida la cabecera
como metal/core/nvg_metallib.c: en el offset 24 cuatro pares (offset, talla) u64 (lista de funciones, metadatos
públicos, privados y bitcode); la lista de funciones empieza con un u32 de recuento que no entra en su talla. El final
de la biblioteca es el máximo offset+talla, contando las secciones que la extensión de cabecera (HDYN, VLST, ILST,
RLST, tras la lista de funciones) pone detrás del bitcode, y tiene que ser la talla u64 del offset 16. La lista de funciones se recorre etiqueta a etiqueta hasta ENDT (NAME,
TYPE, OFFT, MDSZ) y cada módulo tiene que ser bitcode envuelto (0x0B17C0DE). Las coincidencias que no pasan se anotan
con su motivo y se descartan.

Las bibliotecas válidas se guardan, una vez por sha256, en <dir de salida>/metallibs/<sha256>.metallib, y el
inventario en <dir de salida>/metallibs.json: por aparición, la etiqueta y la ruta relativa a ella (nunca la ruta
absoluta, que lleva el nombre de usuario), el offset, la talla, el sha256 y sus funciones (nombre, TYPE y etapa).
Solo biblioteca estándar de python3.
"""
import hashlib
import json
import os
import struct
import sys

TIPOS = {0: 'vertex', 1: 'fragment', 2: 'kernel', 3: 'unqualified', 4: 'visible', 5: 'extern', 6: 'intersection',
         7: 'mesh', 8: 'object'}
TROZO = 64 << 20
MAX_LIB = 512 << 20  # una biblioteca que diga medir más se descarta


def u32(b, o):
    return struct.unpack_from('<I', b, o)[0]


def u64(b, o):
    return struct.unpack_from('<Q', b, o)[0]


def validar(f, pos, tam_fichero):
    """(bytes de la biblioteca, [funciones], cabecera) o (None, motivo, None)."""
    f.seek(pos)
    h = f.read(88)
    if len(h) < 88:
        return None, 'cabecera cortada por el final del fichero', None
    pares = [(u64(h, 24 + 16 * i), u64(h, 32 + 16 * i)) for i in range(4)]
    fl_off, fl_size = pares[0]
    bc_off, bc_size = pares[3]
    cab = {'version_formato': list(struct.unpack_from('<HH', h, 6)), 'so': list(struct.unpack_from('<HH', h, 12)),
           'talla_cabecera': u64(h, 16)}
    if fl_off < 88 or bc_off < 88:
        return None, 'offsets de sección dentro de la cabecera', None
    fin = 0
    for i, (o, s) in enumerate(pares):
        extra = 4 if i == 0 else 0
        if o > MAX_LIB or s > MAX_LIB:
            return None, 'sección de talla u offset imposible (> 512 MiB)', None
        fin = max(fin, o + s + extra)
    if pos + fin > tam_fichero:
        return None, 'secciones fuera del fichero', None
    if fl_size < 8 and fl_size != 0:
        return None, 'lista de funciones demasiado corta', None
    f.seek(pos)
    d = f.read(fin)
    n = u32(d, fl_off)
    if n == 0 or n > fl_size // 8:
        return None, f'recuento de funciones imposible ({n})', None
    p, fl_fin = fl_off + 4, fl_off + 4 + fl_size
    funcs = []
    for _ in range(n):
        if fl_fin - p < 4:
            return None, 'entrada de función fuera de la lista', None
        esz = u32(d, p)
        if esz < 8 or fl_fin - p < esz:
            return None, 'talla de entrada fuera de la lista', None
        q, e = p + 4, p + esz
        fn = {}
        while True:
            if e - q < 4:
                return None, 'entrada sin ENDT', None
            tag = d[q:q + 4]
            if tag == b'ENDT':
                break
            if e - q < 6:
                return None, 'etiqueta fuera de la entrada', None
            ts = struct.unpack_from('<H', d, q + 4)[0]
            v = q + 6
            if e - v < ts:
                return None, 'etiqueta más larga que la entrada', None
            val = d[v:v + ts]
            if tag == b'NAME':
                if b'\0' not in val:
                    return None, 'NAME sin NUL', None
                fn['nombre'] = val.split(b'\0', 1)[0].decode('utf-8', 'replace')
            elif tag == b'TYPE' and ts >= 1:
                fn['type'] = val[0]
            elif tag == b'OFFT' and ts == 24:
                fn['_mod_off'] = u64(val, 16)
            elif tag == b'MDSZ' and ts == 8:
                fn['_mod_size'] = u64(val, 0)
            q = v + ts
        if not all(k in fn for k in ('nombre', 'type', '_mod_off', '_mod_size')):
            return None, 'función sin NAME, TYPE, OFFT o MDSZ', None
        mo, ms = fn.pop('_mod_off'), fn.pop('_mod_size')
        if ms < 20 or mo + ms > bc_size:
            return None, 'módulo de función fuera del bitcode', None
        if u32(d, bc_off + mo) != 0x0B17C0DE:
            return None, 'módulo de función que no es bitcode envuelto', None
        fn['etapa'] = TIPOS.get(fn['type'], f"desconocido_{fn['type']}")
        fn['talla_air'] = ms
        funcs.append(fn)
        p += esz
    # extensión de cabecera (bibliotecas recientes): etiquetas tras la lista de funciones hasta ENDT; HDYN, VLST, ILST
    # y RLST son pares (offset, talla) de secciones que van detrás del bitcode y entran en la biblioteca
    q, ext = fl_fin, []
    lim = min(o for o, _ in pares[1:])
    while lim - q >= 4 and d[q:q + 4] != b'ENDT':
        if lim - q < 6:
            break
        tag, ts = d[q:q + 4].decode('latin-1'), struct.unpack_from('<H', d, q + 4)[0]
        if q + 6 + ts > lim:
            return None, 'etiqueta de la extensión de cabecera fuera de su sitio', None
        ext.append(tag)
        if tag in ('HDYN', 'VLST', 'ILST', 'RLST') and ts == 16:
            o, s = u64(d, q + 6), u64(d, q + 14)
            if o > MAX_LIB or s > MAX_LIB:
                return None, f'sección {tag} de talla u offset imposible', None
            fin = max(fin, o + s)
        q += 6 + ts
    cab['extension'] = ext
    if pos + fin > tam_fichero:
        return None, 'secciones de la extensión fuera del fichero', None
    if fin > len(d):
        f.seek(pos)
        d = f.read(fin)
    cab['talla_cabecera_coincide'] = cab['talla_cabecera'] == fin
    if not cab['talla_cabecera_coincide']:
        return None, f"la talla de la cabecera ({cab['talla_cabecera']}) no es el final calculado ({fin})", None
    return d, funcs, cab


def ficheros(ruta):
    if os.path.isfile(ruta):
        yield ruta
        return
    for raiz, dirs, fs in os.walk(ruta, onerror=None):
        dirs.sort()
        for x in sorted(fs):
            p = os.path.join(raiz, x)
            if os.path.isfile(p) and not os.path.islink(p):
                yield p


def buscar(f, tam):
    """Offsets de cada b'MTLB' del fichero."""
    pos, cola = 0, b''
    while pos < tam:
        f.seek(pos)
        b = f.read(TROZO)
        if not b:
            break
        buf = cola + b
        base = pos - len(cola)
        i = buf.find(b'MTLB')
        while i >= 0:
            yield base + i
            i = buf.find(b'MTLB', i + 1)
        cola = buf[-3:]
        pos += len(b)


def main():
    if len(sys.argv) < 3:
        raise SystemExit(__doc__)
    sal = os.path.abspath(sys.argv[1])
    os.makedirs(os.path.join(sal, 'metallibs'), exist_ok=True)
    apariciones, errores, vistos = [], [], {}
    for arg in sys.argv[2:]:
        etiqueta, ruta = arg.split('=', 1)
        if not os.path.exists(ruta):
            errores.append({'etiqueta': etiqueta, 'ruta': '.', 'error': 'no existe'})
            continue
        try:
            lista = list(ficheros(ruta))
        except OSError as e:
            errores.append({'etiqueta': etiqueta, 'ruta': '.', 'error': f'{type(e).__name__}: {e.strerror}'})
            continue
        for p in lista:
            rel = os.path.relpath(p, ruta) if os.path.isdir(ruta) else os.path.basename(p)
            try:
                tam = os.path.getsize(p)
                with open(p, 'rb') as f:
                    offs = list(buscar(f, tam))
                    for off in offs:
                        d, r, cab = validar(f, off, tam)
                        rec = {'etiqueta': etiqueta, 'fichero': rel, 'offset': off}
                        if d is None:
                            rec.update(valida=False, motivo=r)
                        else:
                            sha = hashlib.sha256(d).hexdigest()
                            rec.update(valida=True, sha256=sha, talla=len(d), cabecera=cab, funciones=r,
                                       repetida=sha in vistos)
                            if sha not in vistos:
                                vistos[sha] = rec
                                with open(os.path.join(sal, 'metallibs', sha + '.metallib'), 'wb') as o:
                                    o.write(d)
                        apariciones.append(rec)
            except OSError as e:
                errores.append({'etiqueta': etiqueta, 'ruta': rel, 'error': f'{type(e).__name__}: {e.strerror}'})
    json.dump({'apariciones': apariciones, 'errores': errores, 'unicas': len(vistos)},
              open(os.path.join(sal, 'metallibs.json'), 'w'), indent=1, ensure_ascii=False)
    val = [a for a in apariciones if a['valida']]
    print(f'apariciones {len(apariciones)}, válidas {len(val)}, únicas {len(vistos)}, '
          f'funciones (únicas) {sum(len(v["funciones"]) for v in vistos.values())}, errores {len(errores)}')


if __name__ == '__main__':
    main()
