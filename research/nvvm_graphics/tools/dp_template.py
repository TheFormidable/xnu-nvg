#!/usr/bin/env python3
"""air2nvvm's own dp and cgopts, without the driver's GLVC of the same shader: the next step after the record words
(resolve_layout.py) towards a GLVC contract without SPIR-V.

Every top-level key of the driver's dp and cgopts falls in one of three kinds:
  device    the same in every compile of an execution model (VPC offsets, banks, feature flags of this driver and
            GPU): a per-model template taken from a capture, checked to be identical across all of its compiles
  state     pipeline state the ICD knows from the pipeline create info, not from the shader: render-target blend
            and formats, the fragment output mask, the outputs the next stage reads, the vertex mode; and the
            workgroup size (localSizeX/Y/Z in glvlo), which Metal sets at dispatch
  shader    what air2nvvm knows about its own shader: the hashes (its identity), the SOLID version and
            canReplaceConstantDepth (ours), the shared memory size, and the register targets per CTA count, which
            follow from the workgroup size (cta_reg_targets below)

usage: dp_template.py derive <out dir> <driver capture dir>[,<dir>...]
         writes <out dir>/model-<m>.yaml (device template of dp and cgopts) and reports any key that is not
         constant although not declared state or shader
       dp_template.py check <template dir> <payload dir> <map> <driver capture dir>[,<dir>...]
         builds dp/cgopts for every mapped shader from the template, our GLVC and the driver's state keys, and
         compares them with the driver's own (all keys but the hashes and the two kept ours)
       dp_template.py apply <template dir> <ours.glvc> <model> <out.glvc> [<driver.glvc for the state keys>]
       dp_template.py payload <template dir> <payload dir> <map> <out dir>
         every GLVC the map names, with its own dp/cgopts and glvOptLevel 2 (the template's state keys stand
         until the hook's "state" splice puts the pipeline's in)
"""
import glob
import hashlib
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import glvc  # noqa: E402
import glvc_splice as G  # noqa: E402

STATE = {'dp': {'perSampleShading', 'fragmentOutputMask', 'numDeadOutputMask', 'deadOutputMask', 'blendOptMode', 'blendOptNumParams',
                'blendOptParams', 'blendOptHasDepthStencilWrites', 'meshUsesTaskShader'},
         'cgopts': {'vertexMode'}}
SHADER = {'dp': {'shaderModuleHash', 'appHash', 'glvSOLIDVersion', 'canReplaceConstantDepth'},
          'cgopts': {'numCtaRegTargets', 'ctaRegTargets', 'totalSharedMemory'}}
OURS_ALWAYS = {'glvSOLIDVersion', 'canReplaceConstantDepth'}


def blocks(sec_text):
    """the top-level keys of a section ('dp:\\n  key: ...') in order, each with its continuation lines"""
    out, cur = [], None
    for line in sec_text.splitlines()[1:]:
        m = re.match(r'^  ([A-Za-z_][A-Za-z0-9_]*):', line)
        if m:
            cur = [m.group(1), [line]]
            out.append(cur)
        elif cur is not None:
            cur[1].append(line)
    return [(k, '\n'.join(ls)) for k, ls in out]


def norm(text):
    return '\n'.join(l.rstrip() for l in text.splitlines())


def sections(y):
    return {s: G.section(y, s) for s in ('dp', 'cgopts')}


def yaml_of(blob):
    return glvc.split(blob)['yaml'].decode().rstrip('\0')


def captures(dirs):
    for d in dirs.split(','):
        for f in sorted(glob.glob(os.path.join(d, '*.icd.glvc'))):
            st = f[:-len('.icd.glvc')] + '.state.txt'
            t = open(st).read() if os.path.exists(st) else ''
            m = re.search(r'^model (\d+)', t, re.M)
            fnv = re.search(r'spirv_fnv1a ([0-9a-f]+)', t)
            yield int(m.group(1)) if m else int(os.path.basename(f).split('-')[1]), fnv.group(1) if fnv else None, f


def derive(out, dirs):
    first, bad = {}, {}
    for model, _, f in captures(dirs):
        y = yaml_of(open(f, 'rb').read())
        for s, m in sections(y).items():
            bl = dict(blocks(m.group(0)))
            key = (model, s)
            if key not in first:
                first[key] = (f, m.group(0), bl)
                continue
            for k, v in bl.items():
                if k in STATE[s] or k in SHADER[s]:
                    continue
                if norm(first[key][2].get(k, '')) != norm(v):
                    bad.setdefault(key, set()).add(k)
    os.makedirs(out, exist_ok=True)
    for model in sorted({m for m, _ in first}):
        with open(os.path.join(out, f'model-{model}.yaml'), 'w') as f:
            f.write(f'# device template of dp and cgopts for execution model {model}: {os.path.basename(first[(model, "dp")][0])}'
                    ' (dp_template.py derive)\n')
            for s in ('dp', 'cgopts'):
                f.write(norm(first[(model, s)][1]) + '\n')
    for (model, s), ks in sorted(bad.items()):
        print(f'model {model} {s}: not constant although device: {sorted(ks)}')
    print(f'templates for models {sorted({m for m, _ in first})}; {sum(map(len, bad.values()))} undeclared varying keys')
    return not bad


def cta_reg_targets(threads):
    """the register limit per thread for 1..n resident CTAs, as the driver writes it for sm_120: 64K registers in
    4 scheduler partitions of 16K, at most 48 warps and 24 CTAs per SM, a partition's warps sharing its 16K
    registers, rounded down to 8 and capped at 255 (checked against every compute compile of captures n7g/n8)"""
    warps = max(1, -(-threads // 32))
    n = min(24, 48 // warps)
    regs = []
    for k in range(1, n + 1):
        per_part = -(-(warps * k) // 4)
        regs.append(min(255, (16384 // (32 * per_part)) // 8 * 8))
    return regs


def shared_bytes(blob):
    g = glvc.split(blob)
    rs = G._records(g['tables'])[:g['info']['entry_points']]
    return sum(rs[i][22] for i in G._shared_arrays(rs))


def local_size(y):
    return tuple(int(G.field(y, k).group(2).strip(), 0) for k in ('localSizeX', 'localSizeY', 'localSizeZ'))


def own(template_dir, ours_blob, model, state_y=None):
    """our dp/cgopts: the model's template, our shader keys, and the state keys from state_y (the driver's YAML of
    this pipeline) when given, else the template's"""
    t = open(os.path.join(template_dir, f'model-{model}.yaml')).read()
    y = yaml_of(ours_blob)
    tsec, osec = sections(t), sections(y)
    ssec = sections(state_y) if state_y else None
    out = y
    for s in ('dp', 'cgopts'):
        tb = blocks(tsec[s].group(0))
        ob = dict(blocks(osec[s].group(0))) if osec[s] else {}
        sb = dict(blocks(ssec[s].group(0))) if ssec and ssec[s] else {}
        lines = [s + ':']
        for k, v in tb:
            if k in STATE[s] and k in sb:
                v = sb[k]
            elif k in OURS_ALWAYS and k in ob:
                v = ob[k]
            elif s == 'dp' and k in ('shaderModuleHash', 'appHash'):
                h = hashlib.sha256(glvc.split(ours_blob)['bc']).digest()
                v = f'  {k}: 0x{int.from_bytes(h[:8] if k == "shaderModuleHash" else h[8:16], "big"):016X}'
            elif s == 'cgopts' and k == 'totalSharedMemory':
                v = f'  totalSharedMemory: 0x{shared_bytes(ours_blob):08X}'
            elif s == 'cgopts' and k in ('numCtaRegTargets', 'ctaRegTargets') and model == 5:
                x, yy, z = local_size(state_y or y)  # the workgroup size is the pipeline's (Metal sets it at dispatch)
                regs = cta_reg_targets(x * yy * z)
                v = (f'  numCtaRegTargets: 0x{len(regs):08X}' if k == 'numCtaRegTargets' else
                     '  ctaRegTargets:\n' + '\n'.join(f'    - {r}' for r in regs))
            lines.append(v)
        text = '\n'.join(lines) + '\n'
        m = G.section(out, s)
        out = out[:m.start()] + text + out[m.end():] if m else out + text
    # the driver compiles at level 2 without debug info, in every capture
    for k, v in (('glvOptLevel', 'NVVM_OPT_LEVEL_2'), ('glvDebugInfoLevel', 'NVVM_DEBUG_INFO_NONE')):
        m = G.field(out, k)
        if m:
            out = out[:m.start(2)] + ' ' + v + out[m.end(2):]
    return out


def rebuild(ours_blob, y):
    g = glvc.split(ours_blob)
    return g['hdr'] + y.encode() + g['tables'] + g['bc']


def check(tdir, payload, mapf, dirs):
    drv = {}
    for model, fnv, f in captures(dirs):
        if fnv:
            drv.setdefault(fnv, []).append(f)
    tot = same = 0
    todo = []
    for line in open(mapf):
        p = line.split('#')[0].split()
        if len(p) != 3 or not p[1].startswith('fnv:') or p[1][4:] not in drv:
            continue
        model, path = int(p[0]), os.path.join(payload, os.path.basename(p[2]))
        if os.path.exists(path) and os.path.exists(os.path.join(tdir, f'model-{model}.yaml')):
            todo += [(model, path, f) for f in drv[p[1][4:]]]  # every compile: pipelines differ in state
    for model, path, f in todo:
        dy = yaml_of(open(f, 'rb').read())
        y = own(tdir, open(path, 'rb').read(), model, dy)
        diffs = []
        for s in ('dp', 'cgopts'):
            a, b = dict(blocks(sections(y)[s].group(0))), dict(blocks(sections(dy)[s].group(0)))
            for k in sorted(set(a) | set(b)):
                if k in ('shaderModuleHash', 'appHash') or k in OURS_ALWAYS:
                    continue
                if norm(a.get(k, '')) != norm(b.get(k, '')):
                    diffs.append(f'{s}.{k}: ours {a.get(k, "-").strip()[:60]!r} driver {b.get(k, "-").strip()[:60]!r}')
        tot += 1
        same += not diffs
        print(f'{os.path.basename(path)} (model {model}, {os.path.basename(f)[:3]}): {"same as the driver" if not diffs else f"{len(diffs)} keys differ"}')
        for x in diffs[:6]:
            print('    ' + x)
    print(f'{tot} compiles checked, {same} with the driver\'s dp and cgopts (hashes and the two keys kept ours aside)')


def main():
    a = sys.argv[1:]
    if a[:1] == ['derive'] and len(a) == 3:
        sys.exit(0 if derive(a[1], a[2]) else 1)
    if a[:1] == ['check'] and len(a) == 5:
        return check(a[1], a[2], a[3], a[4])
    if a[:1] == ['apply'] and len(a) in (5, 6):
        blob = open(a[2], 'rb').read()
        st = yaml_of(open(a[5], 'rb').read()) if len(a) == 6 else None
        open(a[4], 'wb').write(rebuild(blob, own(a[1], blob, int(a[3]), st)))
        return
    if a[:1] == ['payload'] and len(a) == 5:
        os.makedirs(a[4], exist_ok=True)
        done = set()
        for line in open(a[3]):
            p = line.split('#')[0].split()
            if len(p) != 3 or p[2] in done:
                continue
            done.add(p[2])
            src = os.path.join(a[2], os.path.basename(p[2]))
            blob = open(src, 'rb').read()
            open(os.path.join(a[4], os.path.basename(p[2])), 'wb').write(rebuild(blob, own(a[1], blob, int(p[0]))))
        print(f'{len(done)} GLVCs with their own dp/cgopts in {a[4]}')
        return
    raise SystemExit(__doc__)


if __name__ == '__main__':
    main()
