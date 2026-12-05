#!/usr/bin/env python3
"""Mira dentro de un paquete UnityFS (data.unity3d) sin Unity: cabecera, nodos y, con --buscar, marcas de MSL.

uso: unityfs.py <data.unity3d> <salida.json> [--buscar]

Lee la cabecera (versión del motor, flags y compresión), descomprime la tabla de bloques y nodos (LZ4/LZ4HC con un
descompresor LZ4 de bloque escrito aquí; LZMA con el módulo lzma) y lista los nodos (nombre y talla). Con --buscar
descomprime los bloques de los ficheros serializados (no los .resS/.resource, que son datos en bruto) y cuenta, en el flujo descomprimido, cadenas que delatan MSL o AIR en claro
("metal_stdlib", "xlatMtlMain", "MTLB", "using namespace metal") y las de objetos Shader de Unity ("compressedBlob",
"m_ParsedForm"): el MSL de los Shader de Unity va dentro de compressedBlob, comprimido otra vez con LZ4, así que
ninguna marca en claro no quiere decir que no haya MSL; las que salen son los trozos literales del flujo LZ4
interior (el nombre de la entrada y la primera línea, "xlatMtlMain\0#include <metal_stdlib>"), y se cuentan también
por nodo. Solo biblioteca estándar de python3.
"""
import json
import lzma
import struct
import sys

MARCAS = [b'metal_stdlib', b'xlatMtlMain', b'MTLB', b'using namespace metal', b'compressedBlob', b'm_ParsedForm',
          b'UnityFS']


def lz4_bloque(src, n):
    """Descomprime un bloque LZ4 en bruto (sin marco) de talla descomprimida n."""
    dst = bytearray()
    i, ln = 0, len(src)
    while i < ln:
        tok = src[i]
        i += 1
        lit = tok >> 4
        if lit == 15:
            while True:
                b = src[i]
                i += 1
                lit += b
                if b != 255:
                    break
        dst += src[i:i + lit]
        i += lit
        if i >= ln:
            break
        off = src[i] | src[i + 1] << 8
        i += 2
        ml = tok & 15
        if ml == 15:
            while True:
                b = src[i]
                i += 1
                ml += b
                if b != 255:
                    break
        ml += 4
        ini = len(dst) - off
        if off >= ml:
            dst += dst[ini:ini + ml]
        else:
            for k in range(ml):
                dst.append(dst[ini + k])
    if len(dst) != n:
        raise ValueError(f'LZ4: {len(dst)} bytes, se esperaban {n}')
    return bytes(dst)


def descomprimir(datos, tipo, n):
    if tipo == 0:
        return datos
    if tipo in (2, 3):
        return lz4_bloque(datos, n)
    if tipo == 1:
        props, dic = datos[0], struct.unpack_from('<I', datos, 1)[0]
        filtro = {'id': lzma.FILTER_LZMA1, 'dict_size': dic, 'lc': props % 9, 'lp': (props // 9) % 5,
                  'pb': props // 45}
        return lzma.LZMADecompressor(lzma.FORMAT_RAW, filters=[filtro]).decompress(datos[5:], n)
    raise ValueError(f'compresión {tipo} desconocida')


def cadena(f):
    b = bytearray()
    while True:
        c = f.read(1)
        if not c or c == b'\0':
            return b.decode()
        b += c


def main():
    a = sys.argv[1:]
    if len(a) < 2:
        raise SystemExit(__doc__)
    f = open(a[0], 'rb')
    firma = cadena(f)
    if firma != 'UnityFS':
        raise SystemExit(f'no es UnityFS ({firma!r})')
    ver = struct.unpack('>I', f.read(4))[0]
    gen, motor = cadena(f), cadena(f)
    talla, c_info, u_info, flags = struct.unpack('>QIII', f.read(20))
    if ver >= 7:
        f.seek((f.tell() + 15) // 16 * 16)
    if flags & 0x80:
        f.seek(talla - c_info)
    info = descomprimir(f.read(c_info), flags & 0x3F, u_info)
    datos_ini = f.tell() if not flags & 0x80 else (f.seek(0) or 0)
    if flags & 0x200:
        datos_ini = (datos_ini + 15) // 16 * 16
    p = 16
    nb = struct.unpack_from('>I', info, p)[0]
    p += 4
    bloques = []
    for _ in range(nb):
        u, c, fl = struct.unpack_from('>IIH', info, p)
        bloques.append((u, c, fl))
        p += 10
    nn = struct.unpack_from('>I', info, p)[0]
    p += 4
    nodos = []
    for _ in range(nn):
        off, sz, fl = struct.unpack_from('>QQI', info, p)
        p += 20
        e = info.index(b'\0', p)
        nodos.append({'nombre': info[p:e].decode(), 'offset': off, 'talla': sz, 'flags': fl})
        p = e + 1
    out = {'formato': ver, 'generador': gen, 'motor': motor, 'talla': talla, 'flags': flags,
           'compresion_tabla': flags & 0x3F, 'bloques': nb,
           'compresion_bloques': sorted({fl & 0x3F for _, _, fl in bloques}),
           'talla_descomprimida': sum(u for u, _, _ in bloques), 'nodos': nodos}
    if '--buscar' in a:
        # solo los ficheros serializados: los .resS/.resource son datos en bruto (texturas, mallas, audio)
        rangos = [(n['offset'], n['offset'] + n['talla']) for n in nodos
                  if not n['nombre'].endswith(('.resS', '.resource'))]
        f.seek(datos_ini)
        cuenta = {m.decode(): 0 for m in MARCAS}
        cola, pos, leidos = b'', 0, 0
        por_nodo = {}
        for u, c, fl in bloques:
            if not any(x < pos + u and pos < y for x, y in rangos):
                f.seek(c, 1)
                pos += u
                cola = b''
                continue
            d = descomprimir(f.read(c), fl & 0x3F, u)
            pos += u
            leidos += u
            buf = cola + d
            for m in MARCAS:
                cuenta[m.decode()] += buf.count(m) - cola.count(m)
            k = buf.find(b'xlatMtlMain')
            while k >= 0:
                if k >= len(cola):
                    g = pos - u + k - len(cola)
                    nom = next((n['nombre'] for n in nodos if n['offset'] <= g < n['offset'] + n['talla']), '?')
                    por_nodo[nom] = por_nodo.get(nom, 0) + 1
                k = buf.find(b'xlatMtlMain', k + 1)
            cola = d[-32:]
        out['marcas_en_claro'] = cuenta
        out['xlatMtlMain_por_nodo'] = por_nodo
        out['bytes_examinados'] = leidos
    json.dump(out, open(a[1], 'w'), indent=1, ensure_ascii=False)
    print(json.dumps({k: v for k, v in out.items() if k != 'nodos'}, ensure_ascii=False))
    print(len(nodos), 'nodos')


if __name__ == '__main__':
    main()
