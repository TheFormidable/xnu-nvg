#!/usr/bin/env python3
"""Inventario de una .app de juego sin abrirla ni ejecutarla (solo lectura, biblioteca estándar de python3).

uso: inventario_apps.py <dir de salida> <juego>=<ruta de la .app> [...]

Por juego escribe <dir>/ficheros_<juego>.tsv (ruta relativa a la .app y talla) y añade a <dir>/apps.json:
  - claves de Info.plist (CFBundleIdentifier, versiones, LSMinimumSystemVersion, DTSDKName, ...);
  - talla total y número de ficheros, y tallas por extensión;
  - cada Mach-O de la .app (se reconoce por su número mágico, no por el nombre): tipo, arquitecturas y, por
    arquitectura, cryptid (LC_ENCRYPTION_INFO_64), versión mínima y SDK (LC_BUILD_VERSION) y bibliotecas enlazadas
    (LC_LOAD_DYLIB, LC_LOAD_WEAK_DYLIB, LC_REEXPORT_DYLIB), como lipo -info, otool -l y otool -L;
  - motor, con la prueba que lo dice: UnityPlayer.dylib y la versión de la cabecera UnityFS de data.unity3d, o las
    rutas de fuente que el propio ejecutable lleva en sus cadenas (.../libs/Jet/src/... para Gameloft).
"""
import collections
import json
import os
import plistlib
import re
import struct
import sys

CPU = {0x01000007: 'x86_64', 0x0100000C: 'arm64', 7: 'i386', 12: 'arm'}
TIPO = {1: 'objeto', 2: 'ejecutable', 6: 'dylib', 8: 'bundle', 0xB: 'dsym'}
CLAVES = ['CFBundleIdentifier', 'CFBundleName', 'CFBundleShortVersionString', 'CFBundleVersion', 'CFBundleExecutable',
          'LSMinimumSystemVersion', 'DTSDKName', 'DTPlatformName', 'DTPlatformVersion', 'DTXcode', 'DTXcodeBuild',
          'DTCompiler', 'LSApplicationCategoryType', 'CFBundleSupportedPlatforms', 'GCSupportsControllerUserInteraction',
          'MetalCaptureEnabled', 'NSHighResolutionCapable', 'LSArchitecturePriority']


def cargas(d):
    """Datos de un Mach-O de 64 bits (una arquitectura)."""
    magic, cpu, _, ftype, ncmds = struct.unpack_from('<IiiII', d, 0)
    r = {'tipo': TIPO.get(ftype, ftype), 'cryptid': None, 'bibliotecas': [], 'minos': None, 'sdk': None,
         'firma': False}
    o = 32
    for _ in range(ncmds):
        cmd, size = struct.unpack_from('<II', d, o)
        if cmd in (0xC, 0x80000018, 0x8000001F):
            n = struct.unpack_from('<I', d, o + 8)[0]
            nombre = d[o + n:o + size].split(b'\0', 1)[0].decode()
            r['bibliotecas'].append(nombre + (' (weak)' if cmd == 0x80000018 else ''))
        elif cmd in (0x21, 0x2C):
            r['cryptid'] = struct.unpack_from('<III', d, o + 8)[2]
        elif cmd == 0x32:
            _, minos, sdk = struct.unpack_from('<III', d, o + 8)
            r['minos'] = f'{minos >> 16}.{(minos >> 8) & 255}.{minos & 255}'
            r['sdk'] = f'{sdk >> 16}.{(sdk >> 8) & 255}.{sdk & 255}'
        elif cmd == 0x1D:
            r['firma'] = True
        o += size
    return CPU.get(cpu & 0xFFFFFFFF, hex(cpu)), r


def macho(ruta):
    with open(ruta, 'rb') as f:
        cab = f.read(8)
        if len(cab) < 8:
            return None
        m = struct.unpack_from('>I', cab)[0]
        if m not in (0xCAFEBABE, 0xCFFAEDFE):
            return None
        d = cab + f.read()
    if m == 0xCFFAEDFE:
        arch, r = cargas(d)
        return {arch: r}
    n = struct.unpack_from('>I', d, 4)[0]
    if n > 16:
        return None  # clase Java u otro formato que comparte el mágico
    out = {}
    for i in range(n):
        cpu, _, off, size, _ = struct.unpack_from('>iiIII', d, 8 + 20 * i)
        if struct.unpack_from('<I', d, off)[0] != 0xFEEDFACF:
            continue
        arch, r = cargas(d[off:off + size])
        out[arch] = r
    return out


def motor(app, machos):
    data = os.path.join(app, 'Contents/Resources/Data/data.unity3d')
    if any(m.endswith('UnityPlayer.dylib') for m in machos) and os.path.exists(data):
        with open(data, 'rb') as f:
            b = f.read(64)
        firma, resto = b.split(b'\0', 1)
        gen, ver = resto[4:].split(b'\0')[:2]
        return {'motor': 'Unity ' + ver.decode(), 'prueba': 'Contents/Frameworks/UnityPlayer.dylib y la cabecera '
                f'de Contents/Resources/Data/data.unity3d ({firma.decode()} {gen.decode()} {ver.decode()})'}
    exe = next((m for m in machos if '/MacOS/' in m), None)
    if exe:
        d = open(os.path.join(app, exe), 'rb').read()
        libs = sorted({x.decode() for x in re.findall(rb'/libs/(\w+)/src/', d)})
        if 'Jet' in libs:
            return {'motor': 'Jet (motor propio de Gameloft)', 'prueba': 'rutas de fuente .../game/libs/Jet/src/... y '
                    'macros JET_* en las cadenas del ejecutable; shaders en XML con funciones jet* (Resources/shaders)',
                    'bibliotecas_de_fuente': libs}
    return {'motor': 'desconocido', 'prueba': ''}


def main():
    a = sys.argv[1:]
    if len(a) < 2:
        raise SystemExit(__doc__)
    sal = a[0]
    os.makedirs(sal, exist_ok=True)
    pj = os.path.join(sal, 'apps.json')
    todo = json.load(open(pj)) if os.path.exists(pj) else {}
    for arg in a[1:]:
        juego, app = arg.split('=', 1)
        info = plistlib.load(open(os.path.join(app, 'Contents/Info.plist'), 'rb'))
        filas, machos, ext = [], {}, collections.Counter()
        for raiz, dirs, fs in os.walk(app):
            dirs.sort()
            for x in sorted(fs):
                p = os.path.join(raiz, x)
                if os.path.islink(p) or not os.path.isfile(p):
                    continue
                rel = os.path.relpath(p, app)
                t = os.path.getsize(p)
                filas.append((rel, t))
                ext[os.path.splitext(x)[1].lower() or '(sin extensión)'] += t
                m = macho(p)
                if m:
                    machos[rel] = {'talla': t, 'arquitecturas': m}
        with open(os.path.join(sal, f'ficheros_{juego}.tsv'), 'w') as f:
            f.write('ruta\ttalla\n')
            for rel, t in filas:
                f.write(f'{rel}\t{t}\n')
        todo[juego] = {'app': os.path.basename(app.rstrip('/')),
                       'info_plist': {k: info[k] for k in CLAVES if k in info},
                       'talla_total': sum(t for _, t in filas), 'ficheros': len(filas),
                       'talla_por_extension': dict(ext.most_common(15)),
                       'macho': machos, **motor(app, machos)}
        print(juego, todo[juego]['motor'], len(filas), 'ficheros', len(machos), 'Mach-O')
    json.dump(todo, open(pj, 'w'), indent=1, ensure_ascii=False, sort_keys=True)


if __name__ == '__main__':
    main()
