#!/usr/bin/env python3
"""Recuento de los shaders XML del motor Jet (Asphalt 8+): técnicas, pasadas y bloques por destino, sin copiar código.

uso: shaders_xml_asphalt.py <carpeta shaders de la .app> <salida.json>

Cada .xml es una <technique> con <pass> y, por pasada, <shader target="GLES2.0|DX11|Metal"> con <vshader>/<fshader>.
El bloque Metal solo trae el cuerpo de vs()/fs(); el ejecutable lo envuelve en su plantilla (#include <metal_stdlib>,
struct VertexOutput, vertex VertexOutput vs(VertexInput in [[stage_in]] ...)) y lo compila en marcha con
newLibraryWithSource:options:error:. Se anotan solo nombres y recuentos: técnicas, pasadas, destinos, líneas de cada
bloque Metal y número de uniforms, atributos, samplers y salidas de vértice declarados. Solo biblioteca estándar de python3.
"""
import collections
import json
import os
import re
import sys
import xml.etree.ElementTree as ET


def main():
    if len(sys.argv) < 3:
        raise SystemExit(__doc__)
    raiz = sys.argv[1]
    tecnicas, errores = [], []
    otros = sorted(x for x in os.listdir(raiz) if not x.endswith('.xml'))
    for x in sorted(os.listdir(raiz)):
        if not x.endswith('.xml'):
            continue
        texto = open(os.path.join(raiz, x), encoding='utf-8', errors='replace').read()
        try:
            t = ET.fromstring(texto)
        except ET.ParseError as e:
            # el motor acepta '&&' sin escapar en atributos (cond="USE_SHADOWMAP && USE_SHADOWS"); se escapa y se repite
            try:
                t = ET.fromstring(re.sub(r'&(?![a-zA-Z]+;|#)', '&amp;', texto))
                errores.append({'fichero': x, 'error': str(e), 'leido_con_amp_escapado': True})
            except ET.ParseError as e2:
                errores.append({'fichero': x, 'error': str(e2), 'leido_con_amp_escapado': False})
                continue
        rec = {'fichero': x, 'tecnica': t.get('name'), 'pasadas': []}
        for p in t.iter('pass'):
            pr = {'nombre': p.get('name'), 'destinos': [], 'lineas_metal': {}}
            for blo in ('uniforms', 'attributes', 'samplers', 'vertexOutputs'):
                e = p.find(blo)
                pr[blo] = len(e.findall('var')) if e is not None else 0
            for sh in p.iter('shader'):
                pr['destinos'].append(sh.get('target'))
                if sh.get('target') == 'Metal':
                    for st in ('vshader', 'fshader'):
                        e = sh.find(st)
                        if e is not None and e.text:
                            pr['lineas_metal'][st] = sum(1 for ln in e.text.splitlines() if ln.strip())
            rec['pasadas'].append(pr)
        tecnicas.append(rec)
    pas = [p for t in tecnicas for p in t['pasadas']]
    destinos = collections.Counter(d for p in pas for d in p['destinos'])
    out = {'xml': sum(1 for x in os.listdir(raiz) if x.endswith('.xml')), 'xml_con_aviso': errores, 'otros_ficheros': otros,
           'tecnicas': len(tecnicas), 'pasadas': len(pas), 'bloques_por_destino': dict(destinos),
           'pasadas_sin_metal': [f"{t['fichero']}:{p['nombre']}" for t in tecnicas for p in t['pasadas']
                                 if 'Metal' not in p['destinos']],
           'lineas_metal_total': sum(n for p in pas for n in p['lineas_metal'].values()), 'detalle': tecnicas}
    json.dump(out, open(sys.argv[2], 'w'), indent=1, ensure_ascii=False)
    print({k: v for k, v in out.items() if k not in ('detalle', 'otros_ficheros')})


if __name__ == '__main__':
    main()
