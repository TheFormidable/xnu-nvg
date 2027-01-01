#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Lo que los protocolos de Metal de una caché de macOS exigen y ninguna clase NVGMetal (ni su base de Apple) responde.

uso: cruce_cache.py NUEVA.json [VIEJA.json] [--opcionales]      (los dos, de metal_cache.py)

Con VIEJA (una versión donde NVGMetal ya funciona) solo sale lo que la nueva añade: eso es lo que hay que escribir.
"""
import json, os, subprocess, sys

AQUI = os.path.dirname(os.path.abspath(__file__))
args = [a for a in sys.argv[1:] if not a.startswith('--')]
if not args:
    sys.exit(__doc__)
nueva = json.load(open(args[0]))
vieja = json.load(open(args[1])) if len(args) > 1 else None
opc = '--opcionales' in sys.argv
C = json.loads(subprocess.check_output([sys.executable, '-I', os.path.join(AQUI, '..', 'juegos', 'nvgmetal_selectores.py'),
                                        os.path.join(AQUI, '..', '..', 'frontal')]))['classes']


def pide(api, p, visto=None):
    visto = visto if visto is not None else set()
    P = api['protocolos'].get(p)
    if p == 'NSObject' or p in visto or not P:
        return {}
    visto.add(p)
    r = {}
    for q in P['padres']:
        r.update(pide(api, q, visto))
    r.update({s: p for s in P['obligatorios'] + (P['opcionales'] if opc else [])})
    return r


total = 0
for n in sorted(C):
    cadena, k = [], n
    while k in C:
        cadena.append(k)
        k = C[k]['super']
    if k == 'NSProxy':
        continue
    tiene = set().union(*(C[a]['selectors'] for a in cadena))
    while k in nueva['clases']:                      # la base de Apple en la versión nueva
        tiene |= set(nueva['clases'][k]['metodos'])
        k = nueva['clases'][k]['super']
    falta = {}
    for p in set().union(*(C[a]['protocols'] for a in cadena)):
        # Apple pregunta a sus clases por el protocolo privado que amplía el público
        for q in (p, p + 'SPI'):
            antes = pide(vieja, q) if vieja else {}
            falta.update({s: d for s, d in pide(nueva, q).items() if s not in tiene and s not in antes})
    if falta:
        total += len(falta)
        print('## %s: %d' % (n, len(falta)))
        for s in sorted(falta):
            print('   %s: %s' % (falta[s], s))
print('TOTAL', total)
