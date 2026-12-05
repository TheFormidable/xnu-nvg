#!/usr/bin/env python3
"""Selectores que implementa el frontal de NVGMetal (metal/frontal/*.m, *.h), por clase y por protocolo Metal.

uso: nvgmetal_selectores.py [DIR_FRONTAL] > nvgmetal-selectores.json

Lee las @interface (superclase y protocolos), las @implementation y sus categorías, las definiciones de métodos
(- / +) y las @property / @synthesize. Un protocolo queda cubierto por la unión de las clases que lo adoptan, con la
herencia entre clases NVGMTL incluida. No compila nada: es un analizador de texto para el inventario P9.
"""
import json, os, re, sys

D = sys.argv[1] if len(sys.argv) > 1 else os.path.join(os.path.dirname(__file__), '..', '..', 'frontal')

def strip_comments(s):
    s = re.sub(r'/\*.*?\*/', ' ', s, flags=re.S)
    return re.sub(r'//[^\n]*', '', s)

def selector_of(sig):
    """'- (id)foo:(T)a bar:(U)b' -> 'foo:bar:'; '- (void)foo' -> 'foo'"""
    sig = re.sub(r'^[-+]\s*\([^)]*(?:\([^)]*\)[^)]*)*\)\s*', '', sig.strip())
    parts = re.findall(r'(\w*)\s*:\s*\((?:[^()]|\([^()]*\))*\)\s*\w+', sig)
    if parts:
        return ''.join(p + ':' for p in parts)
    m = re.match(r'(\w+)', sig)
    return m.group(1) if m else None

def prop_selectors(decl):
    attrs = re.match(r'@property\s*\(([^)]*)\)', decl)
    attrs = attrs.group(1) if attrs else ''
    name = re.search(r'(\w+)\s*;\s*$', decl.strip())
    if not name:
        return []
    n = name.group(1)
    g = re.search(r'getter\s*=\s*(\w+)', attrs)
    out = [g.group(1) if g else n]
    if 'readonly' not in attrs:
        s = re.search(r'setter\s*=\s*([\w:]+)', attrs)
        out.append(s.group(1) if s else 'set' + n[0].upper() + n[1:] + ':')
    return out

# un método que solo rechaza (motivo + nil/NO) sin llamar a nvg-core ni delegar en otro método propio
REFUSE = re.compile(r'refuse|NVGMTLError|not supported|not offered|unsupported', re.I)
WORK = re.compile(r'\bnvg_\w+\s*\(|NVGMTLMake|\[\s*self\s+(?!refuse|failEncoding|fail)\w+:|\[\s*super\b|objc_msgSendSuper|alloc\]')

classes = {}   # name -> {super, protocols, selectors:set, refuses:set, files:set}
def cls(n):
    return classes.setdefault(n, {'super': None, 'protocols': set(), 'selectors': set(), 'refuses': set(),
                                  'class_selectors': set(), 'files': set()})

for f in sorted(os.listdir(D)):
    if not f.endswith(('.m', '.h')):
        continue
    src = strip_comments(open(os.path.join(D, f), errors='replace').read())
    for m in re.finditer(r'@interface\s+(\w+)\s*(?::\s*(\w+))?\s*(?:\(\s*\w*\s*\))?\s*(?:<([^>]*)>)?(.*?)@end', src, re.S):
        c = cls(m.group(1))
        if m.group(2):
            c['super'] = m.group(2)
        if m.group(3):
            c['protocols'] |= {p.strip() for p in m.group(3).split(',') if p.strip()}
        for p in re.finditer(r'@property[^;]*;', m.group(4)):
            c['selectors'].update(prop_selectors(p.group(0)))
    for m in re.finditer(r'@implementation\s+(\w+)(?:\s*\(\s*(\w*)\s*\))?(.*?)@end', src, re.S):
        c = cls(m.group(1)); c['files'].add(f)
        body = m.group(3)
        for s in re.finditer(r'@synthesize\s+([^;]+);', body):
            for item in s.group(1).split(','):
                n = item.split('=')[0].strip()
                c['selectors'].update([n, 'set' + n[0].upper() + n[1:] + ':'])
        for d in re.finditer(r'^\s*([-+])\s*\(([^{;]*?)\{', body, re.M | re.S):
            sel = selector_of(d.group(1) + ' (' + d.group(2))
            if not sel:
                continue
            (c['class_selectors'] if d.group(1) == '+' else c['selectors']).add(sel)
            i, depth = d.end(), 1
            while i < len(body) and depth:
                depth += {'{': 1, '}': -1}.get(body[i], 0); i += 1
            mb = body[d.end():i]
            if REFUSE.search(mb) and not WORK.search(mb):
                c['refuses'].add(sel)

def lineage(n):
    seen = []
    while n in classes and n not in seen:
        seen.append(n); n = classes[n]['super']
    return seen

protocols = {}
for n in classes:
    if not n.startswith('NVGMTL'):
        continue
    sels = set().union(*(classes[a]['selectors'] for a in lineage(n)))
    protos = set().union(*(classes[a]['protocols'] for a in lineage(n)))
    refs = set().union(*(classes[a]['refuses'] for a in lineage(n)))
    for p in protos:
        protocols.setdefault(p, {'classes': [], 'selectors': set(), 'refuses': set()})
        protocols[p]['classes'].append(n)
        protocols[p]['selectors'] |= sels
        protocols[p]['refuses'] |= refs

out = {
    'frontal': os.path.abspath(D),
    'classes': {n: {'super': c['super'], 'protocols': sorted(c['protocols']), 'files': sorted(c['files']),
                    'selectors': sorted(c['selectors']), 'refuses': sorted(c['refuses']),
                    'class_selectors': sorted(c['class_selectors'])}
                for n, c in sorted(classes.items())},
    'protocols': {p: {'classes': sorted(v['classes']), 'selectors': sorted(v['selectors']),
                      'refuses': sorted(v['refuses'] & v['selectors'])}
                  for p, v in sorted(protocols.items())},
}
json.dump(out, sys.stdout, indent=1, ensure_ascii=False)
print()
