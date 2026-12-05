#!/usr/bin/env python3
"""Qué datos de reflexión trae el AIR de los juegos: buffers (con struct_type_info), texturas, samplers, atributos de
vértice, entradas y salidas del fragment, framebuffer fetch y function constants (solo CPU y lectura).

uso: reflexion_air.py <dir p9> <llvm-dis> <dir de salida> [--air2nvvm BIN]

<dir p9> es el de metallibs.py (metallibs.json y metallibs/<sha256>.metallib). Por cada biblioteca distinta y cada
función se recorta el módulo de la función (OFFT y MDSZ de la lista de funciones), se pasa por llvm-dis (LLVM 20 de
MacPorts) y se lee su metadata con nombre: !air.vertex / !air.fragment / !air.kernel dan, por entrada, la lista de
salidas y la de argumentos. De cada nodo se anota el tipo (air.buffer, air.texture, air.sampler, air.vertex_input,
air.fragment_input, air.render_target, ...) y sus claves (air.location_index y su recuento, air.address_space,
air.arg_name, air.arg_type_name, air.arg_type_size, air.arg_type_align_size, air.buffer_size, acceso). air.struct_type_info
es una lista de miembros (offset, talla del elemento, longitud de array o 0, tipo, nombre) seguidos de sus atributos,
que pueden traer otro air.struct_type_info (struct anidado) o air.indirect_argument.

Con --air2nvvm también:
  - compara los argumentos que da `air2nvvm --classify` (los que NVGMetal usa hoy para MTLFunction.arguments) con
    los leídos aquí, por tipo;
  - vuelve a pasar cada función con la function constant rp_output_remap_mask con `--fc rp_output_remap_mask=0` y
    `=15` en vez de --fc-default, y guarda la última línea tal cual.

Escribe <salida>/reflexion.json (una entrada por función) y <salida>/reflexion.md (resúmenes). Solo nombres, tipos,
recuentos e índices: nada de código. Solo biblioteca estándar de python3.
"""
import collections
import json
import os
import re
import struct
import subprocess
import sys
import tempfile


def modulos(b):
    """[(nombre, etapa TYPE, bytes del módulo)] de un metallib ya validado."""
    fo, fs = struct.unpack_from('<QQ', b, 24)
    bo = struct.unpack_from('<Q', b, 72)[0]
    n = struct.unpack_from('<I', b, fo)[0]
    p, out = fo + 4, []
    for _ in range(n):
        esz = struct.unpack_from('<I', b, p)[0]
        q, f = p + 4, {}
        while b[q:q + 4] != b'ENDT':
            ts = struct.unpack_from('<H', b, q + 4)[0]
            v, t = b[q + 6:q + 6 + ts], b[q:q + 4]
            if t == b'NAME':
                f['n'] = v.split(b'\0')[0].decode()
            elif t == b'TYPE':
                f['t'] = v[0]
            elif t == b'OFFT':
                f['o'] = struct.unpack_from('<Q', v, 16)[0]
            elif t == b'MDSZ':
                f['s'] = struct.unpack_from('<Q', v, 0)[0]
            q += 6 + ts
        out.append((f['n'], f['t'], b[bo + f['o']:bo + f['o'] + f['s']]))
        p += esz
    return out


# ---- metadata del texto de LLVM ----
def partir(s):
    """Operandos de primer nivel de '!{...}' (respeta comillas, paréntesis y llaves)."""
    out, cur, prof, comillas = [], [], 0, False
    for ch in s:
        if comillas:
            cur.append(ch)
            if ch == '"':
                comillas = False
            continue
        if ch == '"':
            comillas = True
        elif ch in '({<':
            prof += 1
        elif ch in ')}>':
            prof -= 1
        elif ch == ',' and prof == 0:
            out.append(''.join(cur).strip())
            cur = []
            continue
        cur.append(ch)
    if ''.join(cur).strip():
        out.append(''.join(cur).strip())
    return out


def operando(t):
    if t.startswith('!"'):
        return ('s', re.sub(r'\\([0-9A-Fa-f]{2})', lambda m: chr(int(m.group(1), 16)), t[2:-1]))
    m = re.fullmatch(r'!(\d+)', t)
    if m:
        return ('n', int(m.group(1)))
    m = re.fullmatch(r'i(\d+) (-?\d+|true|false)', t)
    if m:
        v = m.group(2)
        return ('i', 1 if v == 'true' else 0 if v == 'false' else int(v))
    m = re.search(r'@("[^"]+"|[\w.$]+)', t)
    if m:
        return ('g', m.group(1).strip('"'))
    return ('?', t)


class Meta:
    def __init__(self, ll):
        self.nodos = {int(a): [operando(x) for x in partir(b)]
                      for a, b in re.findall(r'^!(\d+) = (?:distinct )?!\{(.*)\}$', ll, re.M)}
        self.nombrados = {a: [int(x) for x in re.findall(r'!(\d+)', b)]
                          for a, b in re.findall(r'^!([\w.]+) = !\{(.*)\}$', ll, re.M)}

    def nodo(self, op):
        return self.nodos.get(op[1], []) if op and op[0] == 'n' else []


def tras(ops, clave, n=1):
    for i, o in enumerate(ops):
        if o == ('s', clave) and i + n < len(ops) + 0:
            vals = ops[i + 1:i + 1 + n]
            return [v[1] for v in vals] if n > 1 else vals[0][1] if vals else None
    return None


def tiene(ops, clave):
    return ('s', clave) in ops


def struct_info(meta, ops, prof=0):
    """Miembros de air.struct_type_info: [{offset, talla, array, tipo, nombre, [miembros], [indirecto]}]."""
    out, i = [], 0
    while i + 4 < len(ops):
        if not (ops[i][0] == ops[i + 1][0] == ops[i + 2][0] == 'i' and ops[i + 3][0] == ops[i + 4][0] == 's'):
            i += 1
            continue
        m = {'offset': ops[i][1], 'talla': ops[i + 1][1], 'array': ops[i + 2][1], 'tipo': ops[i + 3][1],
             'nombre': ops[i + 4][1]}
        i += 5
        while i + 1 < len(ops) and ops[i][0] != 'i':
            k = ops[i][1]
            if k == 'air.struct_type_info' and prof < 8:
                m['miembros'] = struct_info(meta, meta.nodo(ops[i + 1]), prof + 1)
            elif k == 'air.indirect_argument':
                ia = meta.nodo(ops[i + 1])
                m['indirecto'] = ia[1][1] if len(ia) > 1 else '?'
            i += 2
        out.append(m)
    return out


def acceso(ops):
    for a in ('air.read_write', 'air.write', 'air.read', 'air.sample'):
        if tiene(ops, a):
            return a[4:]
    return ''


def entrada(meta, ops):
    """Un argumento de entrada."""
    fc = None
    if ops and ops[0] == ('s', 'air.function_constant'):
        fc = meta.nodo(ops[1])
        fc = fc[2][1] if len(fc) > 2 else '?'
        ops = ops[2:]
    elif len(ops) > 2 and ops[1] == ('s', 'air.function_constant'):  # (i32 n, air.function_constant, !pred, kind, ...)
        fc = meta.nodo(ops[2])
        fc = fc[2][1] if len(fc) > 2 else '?'
        ops = [ops[0]] + ops[3:]
    idx = ops[0][1] if ops and ops[0][0] == 'i' else None
    kind = ops[1][1] if len(ops) > 1 and ops[1][0] == 's' else '?'
    loc = tras(ops, 'air.location_index', 2)
    r = {'arg': idx, 'tipo_air': kind, 'nombre': tras(ops, 'air.arg_name'), 'tipo': tras(ops, 'air.arg_type_name')}
    if fc:
        r['fc'] = fc
    if loc:
        r['indice'], r['recuento'] = loc[0], loc[1]
    if kind in ('air.buffer', 'air.indirect_buffer'):
        r.update(espacio=tras(ops, 'air.address_space'), talla=tras(ops, 'air.arg_type_size'),
                 alineacion=tras(ops, 'air.arg_type_align_size'), buffer_size=tras(ops, 'air.buffer_size'),
                 acceso=acceso(ops))
        st = tras(ops, 'air.struct_type_info')
        if st is not None:
            r['struct'] = struct_info(meta, meta.nodos.get(st, []))
    elif kind == 'air.texture':
        r['acceso'] = acceso(ops)
    elif kind == 'air.fragment_input':
        r['clave'] = ops[2][1] if len(ops) > 2 and ops[2][0] == 's' else None
        r['interp'] = [o[1][4:] for o in ops if o[0] == 's' and o[1] in ('air.center', 'air.centroid', 'air.sample',
                       'air.perspective', 'air.no_perspective', 'air.flat')]
    elif kind == 'air.render_target':
        r['rt'] = ops[2][1] if len(ops) > 2 else None  # entrada [[color(n)]]: (idx, kind, n, index)
    if tiene(ops, 'air.arg_unused'):
        r['sin_uso'] = True
    return r


def salida(meta, ops):
    fc = None
    if ops and ops[0] == ('s', 'air.function_constant'):
        fc = meta.nodo(ops[1])
        fc = fc[2][1] if len(fc) > 2 else '?'
        ops = ops[2:]
    kind = ops[0][1] if ops else '?'
    r = {'tipo_air': kind, 'nombre': tras(ops, 'air.arg_name'), 'tipo': tras(ops, 'air.arg_type_name')}
    if fc:
        r['fc'] = fc
    if kind == 'air.render_target':
        a, b = (ops[1], ops[2]) if len(ops) > 2 else (('?', None), ('?', None))
        r['rt'] = a[1] if a[0] == 'i' else f'expresión @{a[1]}'
        r['index'] = b[1]
    elif kind == 'air.vertex_output':
        r['clave'] = ops[1][1] if len(ops) > 1 and ops[1][0] == 's' else None
    return r


def leer_funcion(ll, nombre):
    meta = Meta(ll)
    for etapa in ('vertex', 'fragment', 'kernel', 'mesh', 'object'):
        for ref in meta.nombrados.get('air.' + etapa, []):
            n = meta.nodos.get(ref, [])
            if not n or n[0] != ('g', nombre):
                continue
            refs = [o for o in n[1:] if o[0] == 'n']
            outs = [salida(meta, meta.nodo(o)) for o in meta.nodo(refs[0])] if etapa in ('vertex', 'fragment') and refs else []
            ins = [entrada(meta, meta.nodo(o)) for o in meta.nodo(refs[-1])] if refs else []
            fcs = []
            for r in meta.nombrados.get('air.function_constants', []):
                f = meta.nodos.get(r, [])
                if len(f) >= 4:
                    fcs.append({'nombre': f[2][1], 'tipo': f[1][1], 'indice': f[3][1]})
            lv = meta.nodos.get((meta.nombrados.get('air.language_version') or [-1])[0], [])
            return {'etapa_air': etapa, 'salidas': outs, 'entradas': ins, 'function_constants': fcs,
                    'lenguaje': '.'.join(str(o[1]) for o in lv[1:]) if lv else ''}
    return {'etapa_air': '?', 'salidas': [], 'entradas': [], 'function_constants': [], 'lenguaje': ''}


def air2nvvm(bin_, lib, fn, extra):
    p = subprocess.run([bin_, lib, '--entry', fn, '--classify', '--link-auto', '-o', '/dev/null'] + extra,
                       capture_output=True, text=True, timeout=300)
    lin = (p.stdout.strip().splitlines() or [''])[-1]
    try:
        return json.loads(lin), lin
    except ValueError:
        return None, (p.stderr.strip().splitlines() or [f'exit {p.returncode}'])[-1]


def main():
    a = sys.argv[1:]
    if len(a) < 3:
        raise SystemExit(__doc__)
    p9, llvmdis, sal = a[0], a[1], a[2]
    bin_ = a[a.index('--air2nvvm') + 1] if '--air2nvvm' in a else None
    inv = json.load(open(os.path.join(p9, 'metallibs.json')))
    res, vistos = [], set()
    tmp = tempfile.mkdtemp()
    for ap in inv['apariciones']:
        if not ap['valida'] or ap['sha256'] in vistos:
            continue
        vistos.add(ap['sha256'])
        lib = os.path.join(p9, 'metallibs', ap['sha256'] + '.metallib')
        for nombre, tipo, mod in modulos(open(lib, 'rb').read()):
            bc = os.path.join(tmp, 'm.bc')
            open(bc, 'wb').write(mod)
            ll = subprocess.run([llvmdis, bc, '-o', '-'], capture_output=True, text=True).stdout
            r = {'juego': ap['etiqueta'].split('-')[0], 'biblioteca': ap['sha256'], 'funcion': nombre}
            r.update(leer_funcion(ll, nombre))
            if bin_:
                j, lin = air2nvvm(bin_, lib, nombre, ['--fc-default'])
                if j and j.get('status') == 'ok':
                    suyos = collections.Counter(x['kind'] for x in j.get('arguments', []))
                    mios = collections.Counter({'air.buffer': 'buffer', 'air.texture': 'texture',
                                                'air.sampler': 'sampler'}.get(e['tipo_air'], '')
                                               for e in r['entradas'])
                    mios.pop('', None)
                    r['air2nvvm_argumentos'] = dict(suyos)
                    r['air2nvvm_coincide'] = suyos == mios
                    r['air2nvvm_struct_en_buffers'] = sum(1 for x in j.get('arguments', []) if 'argbuf' in x)
                else:
                    r['air2nvvm_argumentos'] = None
                    r['air2nvvm_rechazo'] = (j or {}).get('message', lin)
                if any(f['nombre'] == 'rp_output_remap_mask' for f in r['function_constants']):
                    r['fc_explicita'] = {}
                    for v in (0, 15):
                        j, lin = air2nvvm(bin_, lib, nombre, ['--fc', f'rp_output_remap_mask={v}'])
                        r['fc_explicita'][str(v)] = lin if not j else {k: j[k] for k in ('status', 'category', 'message')
                                                                        if k in j}
            res.append(r)
    os.remove(os.path.join(tmp, 'm.bc'))
    os.rmdir(tmp)
    res.sort(key=lambda r: (r['juego'], r['etapa_air'], r['biblioteca'], r['funcion']))
    json.dump(res, open(os.path.join(sal, 'reflexion.json'), 'w'), indent=1, ensure_ascii=False)
    open(os.path.join(sal, 'reflexion.md'), 'w').write(resumen(res))
    print(len(res), 'funciones')


# ---- resúmenes ----
def tabla(cab, filas):
    s = '| ' + ' | '.join(cab) + ' |\n|' + '---|' * len(cab) + '\n'
    return s + ''.join('| ' + ' | '.join(str(x) for x in f) + ' |\n' for f in filas)


def miembros_planos(ms, pref=''):
    for m in ms:
        yield pref + m['nombre'], m
        if 'miembros' in m:
            yield from miembros_planos(m['miembros'], pref + m['nombre'] + '.')


def resumen(res):
    md = ['# Datos de reflexión en el AIR de los juegos\n\n',
          'Salida de `metal/tools/juegos/reflexion_air.py`: metadata del AIR de cada función de los metallibs de la '
          'caché Metal (Asphalt 8+: 324 funciones, Angry Birds Reloaded: 47), leída con llvm-dis. Solo nombres, tipos, '
          'recuentos e índices.\n']
    for juego in sorted({r['juego'] for r in res}):
        R = [r for r in res if r['juego'] == juego]
        md.append(f'\n## {juego} ({len(R)} funciones)\n')
        ent = [(r, e) for r in R for e in r['entradas']]
        bufs = [(r, e) for r, e in ent if e['tipo_air'] in ('air.buffer', 'air.indirect_buffer')]
        texs = [(r, e) for r, e in ent if e['tipo_air'] == 'air.texture']
        smps = [(r, e) for r, e in ent if e['tipo_air'] == 'air.sampler']
        por = lambda xs: collections.Counter(id(r) for r, _ in xs)  # noqa: E731
        pb, pt, ps = por(bufs), por(texs), por(smps)
        con_struct = {id(r) for r, e in bufs if 'struct' in e}
        md.append('\n### Buffers, texturas y samplers\n\n')
        filas = []
        for et in ('vertex', 'fragment', 'kernel'):
            Re = [r for r in R if r['etapa_air'] == et]
            if not Re:
                continue
            filas.append((et, len(Re), sum(1 for r in Re if pb[id(r)]), sum(1 for r in Re if id(r) in con_struct),
                          max(pb[id(r)] for r in Re), max(pt[id(r)] for r in Re), max(ps[id(r)] for r in Re)))
        md.append(tabla(('etapa', 'funciones', 'con buffers', 'con buffer con struct_type_info', 'máx. buffers',
                         'máx. texturas', 'máx. samplers'), filas))
        md.append('\n' + tabla(('buffers por función', 'funciones'),
                               sorted(collections.Counter(pb[id(r)] for r in R).items())))
        md.append('\n' + tabla(('texturas por función', 'funciones'),
                               sorted(collections.Counter(pt[id(r)] for r in R).items())))
        md.append('\n' + tabla(('samplers por función', 'funciones'),
                               sorted(collections.Counter(ps[id(r)] for r in R).items())))
        if bufs:
            md.append('\n' + tabla(('etapa', 'índice de buffer', 'espacio', 'acceso', 'arg_name', 'arg_type_name',
                                    'buffers'),
                                   [(*k, v) for k, v in collections.Counter(
                                       (r['etapa_air'], e.get('indice'), e.get('espacio'), e.get('acceso'),
                                        e.get('nombre'), e.get('tipo')) for r, e in bufs).most_common()]))
            md.append('\n' + tabla(('struct_type_info', 'buffers'), sorted(collections.Counter(
                'sí' if 'struct' in e else 'no' for _, e in bufs).items())))
            tall = collections.Counter((e.get('talla'), e.get('alineacion'), e.get('buffer_size')) for _, e in bufs)
            md.append(f'\narg_type_size: de {min(t[0] or 0 for t in tall)} a {max(t[0] or 0 for t in tall)} bytes; '
                      f'arg_type_align_size: {sorted({t[1] for t in tall}, key=str)}; buffer_size igual a '
                      f'arg_type_size en {sum(v for t, v in tall.items() if t[0] == t[2])} de {len(bufs)}.\n')
            nm = collections.Counter(len(e['struct']) for _, e in bufs if 'struct' in e)
            md.append('\n' + tabla(('miembros de primer nivel del struct', 'buffers'), sorted(nm.items())))
            tipos = collections.Counter((m['tipo'], m['talla'], 'array' if m['array'] else '')
                                        for _, e in bufs if 'struct' in e for _, m in miembros_planos(e['struct']))
            md.append('\n' + tabla(('tipo de miembro', 'talla del elemento', 'array', 'miembros'),
                                   [(*k, v) for k, v in tipos.most_common()]))
            anid = sum(1 for _, e in bufs if 'struct' in e and any('miembros' in m for m in e['struct']))
            ind = sum(1 for _, e in bufs if 'struct' in e for _, m in miembros_planos(e['struct']) if 'indirecto' in m)
            md.append(f'\nBuffers con struct anidado: {anid}. Miembros con air.indirect_argument (argument buffers): '
                      f'{ind}. Tipos air.indirect_buffer: {sum(1 for _, e in bufs if e["tipo_air"] == "air.indirect_buffer")}.\n')
        if texs:
            md.append('\n' + tabla(('etapa', 'índice de textura', 'arg_type_name', 'acceso', 'texturas'),
                                   [(*k, v) for k, v in collections.Counter(
                                       (r['etapa_air'], e.get('indice'), e.get('tipo'), e.get('acceso'))
                                       for r, e in texs).most_common()]))
        if smps:
            md.append('\n' + tabla(('etapa', 'índice de sampler', 'samplers'),
                                   [(*k, v) for k, v in collections.Counter(
                                       (r['etapa_air'], e.get('indice')) for r, e in smps).most_common()]))
        arr = [(r, e) for r, e in texs + smps + bufs if (e.get('recuento') or 1) > 1]
        md.append(f'\nArgumentos con recuento > 1 (arrays de recursos): {len(arr)}.\n')
        # framebuffer fetch
        fb = [(r, e) for r, e in ent if e['tipo_air'] in ('air.render_target', 'air.color')]
        md.append('\n### Framebuffer fetch\n\n')
        if fb:
            md.append(tabla(('función', 'biblioteca', 'entrada', 'tipo', 'color(n)'),
                            [(r['funcion'], r['biblioteca'][:16], e['nombre'], e['tipo'], e.get('rt'))
                             for r, e in fb]))
        else:
            md.append('Ninguna función lee un color attachment como entrada (ningún argumento air.render_target ni '
                      'air.color en la lista de entradas), aunque todas las bibliotecas se compilaron con '
                      'air.compile.framebuffer_fetch_enable.\n')
        # vértice
        V = [r for r in R if r['etapa_air'] == 'vertex']
        if V:
            vi = [(r, e) for r in V for e in r['entradas'] if e['tipo_air'] == 'air.vertex_input']
            cv = collections.Counter(id(r) for r, _ in vi)
            md.append('\n### Atributos de vértice\n\n')
            md.append(f'Máximo por función: {max(cv[id(r)] for r in V)}; funciones con stage_in: '
                      f'{sum(1 for r in V if cv[id(r)])} de {len(V)}.\n\n')
            md.append(tabla(('tipo (air.arg_type_name)', 'atributos'), collections.Counter(
                e['tipo'] for _, e in vi).most_common()))
            md.append('\n' + tabla(('atributos por función', 'funciones'),
                                   sorted(collections.Counter(cv[id(r)] for r in V).items())))
            md.append('\n' + tabla(('location', 'atributos'), sorted(collections.Counter(
                e.get('indice') for _, e in vi).items(), key=lambda kv: (kv[0] is None, kv[0]))))
            bi = collections.Counter(e['tipo_air'] for r in V for e in r['entradas']
                                     if e['tipo_air'] not in ('air.vertex_input', 'air.buffer', 'air.texture',
                                                              'air.sampler'))
            gi = [f"{e['tipo_air']} {e['nombre']} (si {e['fc']})" for r in V for e in r['entradas'] if e.get('fc')]
            if gi:
                md.append('\nEntradas del vertex bajo function constant: ' + ', '.join(sorted(set(gi))) + '.\n')
            if bi:
                md.append('\nOtras entradas del vertex: ' + ', '.join(f'{k} ({v})' for k, v in bi.most_common()) + '.\n')
            vo = collections.Counter(e['tipo'] for r in V for e in r['salidas'] if e['tipo_air'] == 'air.vertex_output')
            mvo = max(sum(1 for e in r['salidas'] if e['tipo_air'] == 'air.vertex_output') for r in V)
            md.append(f'\nSalidas del vertex (air.vertex_output): máximo {mvo} por función; tipos: '
                      + ', '.join(f'{k} ({v})' for k, v in vo.most_common()) + '.\n')
        # fragment
        F = [r for r in R if r['etapa_air'] == 'fragment']
        if F:
            rts = [(r, e) for r in F for e in r['salidas'] if e['tipo_air'] == 'air.render_target']
            crt = collections.Counter(id(r) for r, _ in rts)
            md.append('\n### Salidas del fragment\n\n')
            md.append(tabla(('render targets por función', 'funciones'),
                            sorted(collections.Counter(crt[id(r)] for r in F).items())))
            md.append('\n' + tabla(('color(n)', 'index', 'tipo', 'bajo function constant', 'salidas'),
                                   [(*k, v) for k, v in collections.Counter(
                                       (str(e['rt']), e.get('index'), e['tipo'], e.get('fc', '')) for _, e in rts)
                                    .most_common()]))
            otras = collections.Counter(e['tipo_air'] for r in F for e in r['salidas'] if e['tipo_air'] != 'air.render_target')
            if otras:
                md.append('\nOtras salidas del fragment: ' + ', '.join(f'{k} ({v})' for k, v in otras.items()) + '.\n')
            fi = collections.Counter(e['tipo'] for r in F for e in r['entradas'] if e['tipo_air'] == 'air.fragment_input')
            md.append('\nEntradas interpoladas del fragment (air.fragment_input), tipos: '
                      + ', '.join(f'{k} ({v})' for k, v in fi.most_common()) + '.\n')
            bi = collections.Counter(e['tipo_air'] for r in F for e in r['entradas']
                                     if e['tipo_air'] not in ('air.fragment_input', 'air.buffer', 'air.texture',
                                                              'air.sampler'))
            if bi:
                md.append('Otras entradas del fragment: ' + ', '.join(f'{k} ({v})' for k, v in bi.most_common()) + '.\n')
        fcs = collections.Counter((f['nombre'], f['tipo'], f['indice']) for r in R for f in r['function_constants'])
        if fcs:
            md.append('\n### Function constants\n\n' + tabla(('nombre', 'tipo', 'índice', 'funciones'),
                                                            [(*k, v) for k, v in fcs.most_common()]))
        if any('air2nvvm_coincide' in r or 'air2nvvm_rechazo' in r for r in R):
            ok = [r for r in R if r.get('air2nvvm_argumentos') is not None]
            md.append(f'\n### Lo que ya da air2nvvm\n\n`air2nvvm --classify --fc-default` traduce {len(ok)} de {len(R)}; '
                      f'en {sum(1 for r in ok if r["air2nvvm_coincide"])} de ellas sus "arguments" (buffer, texture, '
                      'sampler) coinciden en número y tipo con la metadata. Trae índice, acceso, arg_type_name, '
                      'address_space, data_size (arg_type_size), alignment y buffer_size, pero los miembros solo los '
                      'lista para air.indirect_buffer (argument buffers): los de un buffer normal con struct_type_info '
                      f'no salen (buffers con miembros en su salida: {sum(r["air2nvvm_struct_en_buffers"] for r in ok)}).\n')
        fx = [r for r in R if 'fc_explicita' in r]
        if fx:
            md.append('\n### --fc explícito para rp_output_remap_mask\n\n')
            md.append(tabla(('etapa', 'con --fc-default', 'rp_output_remap_mask=0', 'rp_output_remap_mask=15',
                             'funciones'),
                            [(*k, v) for k, v in collections.Counter(
                                (r['etapa_air'],
                                 'traducida' if r.get('air2nvvm_argumentos') is not None else r.get('air2nvvm_rechazo'),
                                 json.dumps(r['fc_explicita']['0'], ensure_ascii=False),
                                 json.dumps(r['fc_explicita']['15'], ensure_ascii=False)) for r in fx).most_common()]))
    return ''.join(md)


if __name__ == '__main__':
    main()
