#!/usr/bin/env python3
"""pb32: the GLVC state keys of each P17 configuration (pb/p17_sweep.c), from a pb-sweep-run.sh run directory.

usage: state_sweep.py <runs/TAG> [--json out.json] [--vectors out.txt]

For every configuration NNN ("P17 cfg NNN <what>" in s/probe.log) and every compile the hook captured for it
(hook-s/*-<model>-cNNN.icd.glvc), the keys tools/dp_template.py declares pipeline state (dp fragmentOutputMask,
numDeadOutputMask, deadOutputMask, blendOptMode, blendOptNumParams, blendOptParams, blendOptHasDepthStencilWrites;
cgopts vertexMode), plus the dp keys that are not declared state but differ between configurations (these are state
too, and dp_template.py would have to learn them).

--vectors writes the driver's exact text of each state key (the key's line and its continuation lines, as the hook's
key_block cuts it) per configuration and stage, the reference metal/core/test_core.c checks nvg_glvc_state.c against:
'c<NNN> <model> <section>.<key> <text with \\ and newlines escaped>', or '-' where the stage has no such key."""
import glob
import json
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import dp_template as T  # noqa: E402

STATE_KEYS = [('dp', k) for k in ('perSampleShading', 'fragmentOutputMask', 'numDeadOutputMask', 'deadOutputMask', 'blendOptMode',
                                  'blendOptNumParams', 'blendOptParams', 'blendOptHasDepthStencilWrites')] + [('cgopts', 'vertexMode')]
IGNORE = T.SHADER['dp'] | T.SHADER['cgopts']
VECTOR_KEYS = STATE_KEYS[:5] + [('dp', 'blendOptEpsilon')] + STATE_KEYS[5:]


def flat(v):
    return ' '.join(v.split()).replace('- mode: ', '| ').replace(' format: ', '/')


def main():
    run = sys.argv[1]
    cfg = {}
    for line in open(os.path.join(run, 's', 'probe.log'), errors='replace'):
        m = re.match(r'P17 cfg (\d+) (?!rc=)(.*)$', line.rstrip())
        if m:
            cfg[int(m.group(1))] = m.group(2)
    rows = []
    for f in sorted(glob.glob(os.path.join(run, 'hook-s', '*.icd.glvc'))):
        m = re.match(r'\d+-(\d+)-c(\d+)\.icd\.glvc$', os.path.basename(f))
        if not m:
            continue
        y = T.yaml_of(open(f, 'rb').read())
        secs = T.sections(y)
        keys, raw = {}, {}
        for s in ('dp', 'cgopts'):
            for k, v in T.blocks(secs[s].group(0)):
                raw[f'{s}.{k}'] = v
                if k not in IGNORE:
                    keys[f'{s}.{k}'] = flat(v.split(':', 1)[1])
        rows.append({'cfg': int(m.group(2)), 'model': int(m.group(1)), 'what': cfg.get(int(m.group(2)), '?'), 'keys': keys,
                     'raw': {f'{s}.{k}': raw.get(f'{s}.{k}') for s, k in VECTOR_KEYS}})
    # every key whose value differs between configurations of the same model
    varying = {}
    for model in sorted({r['model'] for r in rows}):
        rs = [r for r in rows if r['model'] == model]
        names = sorted({k for r in rs for k in r['keys']})
        varying[model] = [k for k in names if len({r['keys'].get(k) for r in rs}) > 1]
        undeclared = [k for k in varying[model] if tuple(k.split('.', 1)) not in STATE_KEYS]
        print(f'== model {model}: {len(rs)} compiles; varying keys: {", ".join(k.split(".", 1)[1] for k in varying[model]) or "none"}')
        if undeclared:
            print(f'   not declared state in dp_template.py: {", ".join(undeclared)}')
        for r in sorted(rs, key=lambda r: r['cfg']):
            print(f'  c{r["cfg"]:03d} {r["what"][:44]:44s} ' + '  '.join(f'{k.split(".", 1)[1]}={r["keys"].get(k)}' for k in varying[model]))
    missing = sorted(set(cfg) - {r['cfg'] for r in rows})
    if missing:
        print('configurations without a capture: ' + ', '.join(f'c{c:03d}' for c in missing))
    if '--vectors' in sys.argv:
        with open(sys.argv[sys.argv.index('--vectors') + 1], 'w') as o:
            o.write(f'# {os.path.basename(os.path.normpath(run))}: GLVC state keys as the driver wrote them (tools/state_sweep.py --vectors)\n')
            for r in sorted(rows, key=lambda r: (r['cfg'], r['model'])):
                o.write(f'# c{r["cfg"]:03d} {r["what"]}\n')
                for key, v in r['raw'].items():
                    o.write(f'c{r["cfg"]:03d} {r["model"]} {key} ' + ('-' if v is None else (v + '\n').replace('\\', '\\\\').replace('\n', '\\n')) + '\n')
    if '--json' in sys.argv:
        json.dump({'rows': rows, 'varying': varying}, open(sys.argv[sys.argv.index('--json') + 1], 'w'), indent=1)


if __name__ == '__main__':
    main()
