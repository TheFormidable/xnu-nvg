#!/usr/bin/env python3
"""Mapa selector -> [protocolo/clase] de la API Metal, sacado de las cabeceras del SDK de macOS.

uso: sdk_metal_map.py <salida.json> [<ruta del SDK>]   (sin ruta: xcrun --show-sdk-path)

Lee las cabeceras Objective-C de Metal, MetalKit, QuartzCore (CAMetalLayer.h y CAMetalDisplayLink.h), MetalFX y
MetalPerformanceShaders (con sus subframeworks MPSCore, MPSImage, MPSMatrix, ...) y anota, por cada @protocol y cada
@interface (también categorías), sus métodos (selector completo, con sus dos puntos) y sus propiedades (getter, o
getter= si lo dice, y setter set<Nombre>: o setter= salvo readonly). Con las mismas reglas lee frameworks que no son
Metal (Foundation, AppKit, el resto de QuartzCore, objc/NSObject.h, GameController, GameKit, AVFoundation, ...): un
selector Metal que también declaran ellos queda en "ajenos" (ambiguo: length, count, label, setLabel:, ...).

Salida JSON: {sdk, selectores: {selector: ["protocolo:MTLDevice", "clase:MTLRenderPassDescriptor", ...]},
              ajenos: {selector: [frameworks]}, tipos: [clases y protocolos Metal]}.
Solo biblioteca estándar de python3.
"""
import glob
import json
import os
import re
import subprocess
import sys

METAL = [('Metal', '*.h'), ('MetalKit', '*.h'), ('QuartzCore', 'CAMetalLayer.h'), ('QuartzCore', 'CAMetalDisplayLink.h'),
         ('MetalFX', '*.h'), ('MetalPerformanceShaders', '*.h')]
AJENOS = ['Foundation', 'AppKit', 'QuartzCore', 'CoreImage', 'GameController', 'GameKit', 'AVFoundation', 'AVFAudio',
          'CoreData', 'CloudKit', 'StoreKit', 'IOSurface', 'CoreMedia', 'AVKit', 'SpriteKit', 'SceneKit']
QUALIF = {'nullable', 'nonnull', '_Nullable', '_Nonnull', '_Null_unspecified', '__kindof', 'const', 'volatile',
          'unsigned', 'signed', 'struct', 'enum', 'union', 'null_unspecified', 'null_resettable', 'class'}


def sin_comentarios(t):
    t = re.sub(r'/\*.*?\*/', ' ', t, flags=re.S)
    return re.sub(r'//[^\n]*', ' ', t)


def sin_grupos(s, a='(', c=')'):
    out, prof = [], 0
    for ch in s:
        if ch == a:
            prof += 1
            out.append(' ')
        elif ch == c and prof:
            prof -= 1
        elif not prof:
            out.append(ch)
    return ''.join(out)


def primer_grupo(s):
    i = s.find('(')
    if i < 0:
        return '', s
    prof = 0
    for j in range(i, len(s)):
        if s[j] == '(':
            prof += 1
        elif s[j] == ')':
            prof -= 1
            if not prof:
                return s[i + 1:j], s[j + 1:]
    return '', s


def metodo(t):
    u = sin_grupos(t)
    if ':' in u:
        ks = re.findall(r'(\w+)\s*:', u)
        return ''.join(k + ':' for k in ks) if ks else None
    m = re.search(r'[A-Za-z_]\w*', u)
    return m.group(0) if m else None


def propiedad(t):
    attrs, resto = ('', t)
    if t.lstrip().startswith('('):
        attrs, resto = primer_grupo(t)
    u = sin_grupos(sin_grupos(resto), '<', '>').replace('*', ' ').replace('^', ' ')
    toks = re.findall(r'[A-Za-z_]\w*', u)
    while toks and (re.fullmatch(r'[A-Z_][A-Z0-9_]*', toks[-1]) or toks[-1] in QUALIF):
        toks.pop()
    if not toks:
        return []
    nombre = toks[-1]
    av = [x.strip() for x in attrs.split(',')]
    g = next((x.split('=', 1)[1].strip() for x in av if x.startswith('getter')), nombre)
    sels = [g]
    if 'readonly' not in av:
        s = next((x.split('=', 1)[1].strip() for x in av if x.startswith('setter')), None)
        sels.append(s if s else 'set' + nombre[0].upper() + nombre[1:] + ':')
    return sels


def leer(ruta, dueno_sel):
    """Añade a dueno_sel {selector: set(dueños)} lo que declara la cabecera; devuelve los tipos declarados."""
    t = sin_comentarios(open(ruta, errors='replace').read())
    tipos = set()
    for m in re.finditer(r'@(protocol|interface)\s+(\w+)', t):
        clase, nombre = m.group(1), m.group(2)
        if re.match(r'\s*[;,]', t[m.end():]):
            continue  # declaración adelantada (@protocol A, B;)
        fin = t.find('@end', m.end())
        if fin < 0:
            continue
        cuerpo = t[m.end():fin]
        dueno = ('protocolo:' if clase == 'protocol' else 'clase:') + nombre
        tipos.add(nombre)
        cuerpo = sin_grupos(cuerpo, '{', '}') if clase == 'interface' else cuerpo
        for st in cuerpo.split(';'):
            st = re.sub(r'^\s*(@(optional|required|public|private|protected|package)\s*)+', '', st).strip()
            i = st.find('@property')
            if i >= 0:
                for s in propiedad(st[i + len('@property'):]):
                    dueno_sel.setdefault(s, set()).add(dueno)
                continue
            mm = re.search(r'(?:^|\s)[-+]\s*\(', st)
            if mm:
                s = metodo(st[mm.end() - 1:])
                if s:
                    dueno_sel.setdefault(s, set()).add(dueno)
    return tipos


def cabeceras(sdk, fw, patron):
    raiz = os.path.join(sdk, 'System/Library/Frameworks', fw + '.framework')
    hs = glob.glob(os.path.join(raiz, 'Headers', patron))
    hs += glob.glob(os.path.join(raiz, 'Frameworks', '*.framework', 'Headers', patron))
    return sorted(hs)


def main():
    if len(sys.argv) < 2:
        raise SystemExit(__doc__)
    sdk = sys.argv[2] if len(sys.argv) > 2 else subprocess.run(['xcrun', '--show-sdk-path'], capture_output=True,
                                                               text=True).stdout.strip()
    metal, tipos, leidas = {}, set(), set()
    for fw, pat in METAL:
        for h in cabeceras(sdk, fw, pat):
            leidas.add(h)
            tipos |= leer(h, metal)
    ajeno = {}
    for fw in AJENOS:
        for h in cabeceras(sdk, fw, '*.h'):
            if h in leidas:
                continue
            sel = {}
            leer(h, sel)
            for s in sel:
                ajeno.setdefault(s, set()).add(fw)
    for h in [os.path.join(sdk, 'usr/include/objc/NSObject.h')]:
        sel = {}
        leer(h, sel)
        for s in sel:
            ajeno.setdefault(s, set()).add('objc')
    ver = subprocess.run(['xcrun', '--sdk', sdk, '--show-sdk-version'], capture_output=True, text=True).stdout.strip()
    ver = 'macOS ' + ver if ver else os.path.basename(os.path.realpath(sdk))
    salida = {'sdk': ver, 'cabeceras_metal': len(leidas),
              'selectores': {s: sorted(d) for s, d in sorted(metal.items())},
              'ajenos': {s: sorted(ajeno[s]) for s in sorted(metal) if s in ajeno},
              'tipos': sorted(tipos)}
    json.dump(salida, open(sys.argv[1], 'w'), indent=1, ensure_ascii=False)
    print(f"SDK {ver}: {len(leidas)} cabeceras Metal, {len(tipos)} tipos, {len(metal)} selectores, "
          f"{len(salida['ajenos'])} ambiguos")


if __name__ == '__main__':
    main()
