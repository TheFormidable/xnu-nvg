#!/usr/bin/env python3
"""Build the interposer payload (GLVCs + map) from a capture of the driver's own compiles.

For every shader the capture holds (NNN-<model>-<entry>.spv + .icd.glvc, written by the interposer in capture mode):
  1. read the descriptor layout the SPIR-V declares (tools/spv_layout.py): that is the pipeline layout the ICD
     compiles against, so it decides air2nvvm's buffer ABI (storage buffer at binding n, or the address table) and
     gives the function-constant values MetalTest baked in;
  2. translate the same function from the AIR fixture with air2nvvm, pack it (tools/air2glvc.py);
  3. refuse it unless every resource it binds is in the SPIR-V layout (same set, binding, kind, read-only);
  4. compile it on the CPU with NVIDIA's libraries exactly as the interposer will: spliced with the driver's
     dp/cgopts/glvOptLevel/local size and the resolved record words from the .icd.glvc (CONTRACT.md §11e),
     GLVDeserializeGLVC + GLVCompileNVVMIRToUCode in mode 3 - the CPU compile is byte-identical to the Mac's (n4);
  4b. refuse it unless its NVuc has the same sections as the driver's own NVuc of that shader: an extra section
     (59: global-variable relocations, 24: ...) is something the ICD does not set up (n4: Xid 13); only jump-table
     and local-memory sections (OPTIONAL_SECTIONS) may be missing from ours, when our code has no BRX or LDL/STL;
  5. write <name>.glvc, <name>.json and the map lines: payload.map matches the exact SPIR-V the capture saw
     (`<model> fnv:<FNV-1a 64 of the SPIR-V> @/<name>.glvc`), payload-byname.map matches by entry name
     (`<model> spv:<name> ...`, for a MetalTest whose translator output changed since the capture).
Shaders that fail any step are listed in manifest.json with the reason and left out of the map (the driver then
compiles them itself, as for any entry the map does not name).

usage: build_payload.py <capture dir> <fixtures dir> <air2nvvm> <probe_stages> <lib dir> <out dir>
env: A2N_ARGS extra air2nvvm flags for every shader (--math approx keeps NVIDIA's MUFU approximations instead of
     Metal's precise math, for an FPS comparison; the default is Metal precision, mathlib/metal_math.c)
"""
import json
import os
import re
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import glvc  # noqa: E402
import glvc_splice  # noqa: E402
import nvuc  # noqa: E402
import spv_layout  # noqa: E402

T = os.path.dirname(os.path.abspath(__file__))
SPLICE = ('dp', 'cgopts', 'opt', 'local', 'records')
# sections the driver's NVuc may carry for code ours does not have: 16 and 0x1210 are BRX jump tables (c[0x1]),
# 21 comes with local memory (LDL/STL). Ours without them sets up nothing for them; any other difference refuses.
OPTIONAL_SECTIONS = {16, 21, 0x1210}  # the interposer's default (NVG_AIR2NVVM_SPLICE)
# sections that describe subroutines: in the driver's simdOps (n7g 037) 58 lists two code ranges (offset, size) that
# its CALL.REL targets, 55 has one record per function (aux 3: the entry and the two) and 83 and 23 come with them.
# Ours is a single function: with no 58 of its own it has no CALL and nothing these sections would describe.
SUBROUTINE_SECTIONS = {23, 55, 58, 83}


def sections(b):
    return [(s['kind'], s['aux'][1] if s['kind'] == 59 else None) for s in nvuc.normalize(b)[1]['sections']]


def fixture_for(fixtures, name):
    pat = re.compile(r'^define [^@]*@%s\(' % re.escape(name), re.M)
    for f in sorted(os.listdir(fixtures)):
        if f.endswith('.ll') and pat.search(open(os.path.join(fixtures, f)).read()):
            return os.path.join(fixtures, f[:-3] + '.air')
    return None


def fnv1a(b):
    h = 0xcbf29ce484222325
    for x in b:
        h = ((h ^ x) * 0x100000001b3) & 0xffffffffffffffff
    return h


def static_sampler_base(lay, refl):
    """The binding MetalTest gave a shader's constexpr sampler: only when the shader has exactly one (air2nvvm puts it
    at 176, NVMTL's base) and the SPIR-V declares exactly one sampler binding its sampler arguments do not explain."""
    smp = [r for r in refl['resources'] if r['kind'] == 'sampler']
    const = [r for r in smp if r['binding'] >= 176]
    if len(const) != 1:
        return None
    args = {(r['set'], r['binding']) for r in smp if r['binding'] < 176}
    free = [k for k, v in lay['bindings'].items() if v['kind'] == 'sampler' and k[0] == const[0]['set'] and k not in args]
    return free[0][1] if len(free) == 1 else None


def local_size(icd):
    y = glvc.split(open(icd, 'rb').read())['yaml'].decode()
    return ','.join(re.search(r'localSize%s:\s*(\d+)' % a, y).group(1) for a in 'XYZ')


def main():
    if len(sys.argv) != 7:
        raise SystemExit(__doc__)
    cap, fixtures, a2n, probe, lib, out = sys.argv[1:]
    os.makedirs(out, exist_ok=True)
    manifest, maplines, namelines, seen = [], [], [], {}
    for spv in sorted(f for f in os.listdir(cap) if f.endswith('.spv')):
        base = spv[:-4]
        model = base.split('-')[1]
        lay = spv_layout.layout(os.path.join(cap, spv))
        name = lay['entry']
        rec = {'capture': base, 'entry': name, 'model': int(model),
               'spirv_fnv1a': '%016x' % fnv1a(open(os.path.join(cap, spv), 'rb').read())}
        manifest.append(rec)
        if not name:
            rec['status'] = 'skipped'
            rec['reason'] = 'the SPIR-V does not name its entry function (no OpName to find the AIR function by)'
            continue
        icd = os.path.join(cap, base + '.icd.glvc')
        flags, why = spv_layout.buffer_abi(lay, int(model))
        air = fixture_for(fixtures, name)
        if why or not air or model not in ('0', '2', '4', '5'):
            rec['status'] = 'skipped'
            rec['reason'] = why or ('no AIR fixture' if not air else f'execution model {model}: vertex (0), tessellation '
                                    'evaluation (2), fragment (4) and compute (5) only so far')
            continue
        flags += spv_layout.fc_flags(os.path.join(cap, spv))
        link, why = spv_layout.link_flags(os.path.join(cap, spv), open(air[:-4] + '.ll').read(), name, int(model))
        if why:
            rec['status'] = 'skipped'
            rec['reason'] = why
            continue
        flags += link
        flags += os.environ.get('A2N_ARGS', '').split()   # e.g. A2N_ARGS="--math approx": the bare MUFU lowering
        glvc_flags = []
        if model == '2':  # quad patch, spacing and vertex order: pipeline state the SPIR-V carries as execution modes
            glvc_flags, why = spv_layout.tess_flags(os.path.join(cap, spv), open(air[:-4] + '.ll').read(), name)
            if why:
                rec['status'] = 'skipped'
                rec['reason'] = why
                continue
        # the same function can reach the ICD as several SPIR-V modules (MetalTest's translator picks storage buffers
        # or the address table per pipeline, function constants differ): one GLVC per distinct ABI
        key = (model, name, tuple(flags))
        if key in seen:
            rec['status'] = 'duplicate'
            first = seen[key]
            if first.get('status') == 'ok' and rec['spirv_fnv1a'] != first['spirv_fnv1a']:
                maplines.append(f"{model} fnv:{rec['spirv_fnv1a']} @/{first['glvc']}")
                rec['glvc'] = first['glvc']
            continue
        variants = sum(1 for k in seen if k[:2] == key[:2])
        seen[key] = rec
        gname = name if not variants else f'{name}.{variants + 1}'
        rec['glvc'] = gname + '.glvc'
        o = os.path.join(out, gname)
        cmd = [a2n, air, '--entry', name, '-o', o + '.bc', '--reflect', o + '.json'] + \
            (['--local-size', local_size(icd)] if model == '5' else []) + flags
        rec['air2nvvm'] = ' '.join([os.path.basename(a2n), os.path.relpath(air, fixtures)] + cmd[2:])
        r = subprocess.run(cmd, capture_output=True, text=True)
        if r.returncode:
            rec['status'] = 'air2nvvm failed'
            rec['reason'] = (r.stderr or r.stdout).strip()[-400:]
            continue
        subprocess.run([sys.executable, '-I', os.path.join(T, 'air2glvc.py'), o + '.bc', o + '.json', o + '.glvc'] + glvc_flags, check=True)
        errs = spv_layout.check(lay, json.load(open(o + '.json')))
        sbase = static_sampler_base(lay, json.load(open(o + '.json')))
        if errs and sbase is not None:  # MetalTest's binding for the one constexpr sampler, read from its layout
            cmd += ['--static-sampler-base', str(sbase)]
            rec['air2nvvm'] += f' --static-sampler-base {sbase}'
            subprocess.run(cmd, check=True, capture_output=True)
            subprocess.run([sys.executable, '-I', os.path.join(T, 'air2glvc.py'), o + '.bc', o + '.json', o + '.glvc'] + glvc_flags, check=True)
            errs = spv_layout.check(lay, json.load(open(o + '.json')))
        if errs:
            rec['status'] = 'layout mismatch'
            rec['reason'] = '; '.join(errs)
            os.remove(o + '.glvc')
            continue
        spliced = o + '.spliced.glvc'
        try:
            glvc_splice.splice(open(o + '.glvc', 'rb').read(), open(icd, 'rb').read(), SPLICE)
        except ValueError as e:
            rec['status'] = 'layout mismatch'
            rec['reason'] = str(e)
            os.remove(o + '.glvc')
            continue
        open(spliced, 'wb').write(glvc_splice.splice(open(o + '.glvc', 'rb').read(), open(icd, 'rb').read(), SPLICE))
        uc = o + '.nvuc'
        if os.path.exists(uc):
            os.remove(uc)
        env = dict(os.environ, NOTRACE='1', STAGES='reload,compile', GLVCIN=spliced, UCOUT=uc)
        r = subprocess.run([probe, lib, '3'], env=env, capture_output=True, text=True)
        if not os.path.exists(uc):
            rec['status'] = 'cpu compile failed'
            rec['reason'] = f'exit {r.returncode}'
            os.remove(o + '.glvc')
            continue
        ub = open(uc, 'rb').read()
        rec['instructions'] = len(nvuc.code(ub)) // 16
        ref = os.path.join(cap, base + '.icd.nvuc')
        if not os.path.exists(ref):
            rec['status'] = 'no driver NVuc to compare sections with'
            os.remove(o + '.glvc')
            continue
        rb = open(ref, 'rb').read()
        rec['driver_instructions'] = len(nvuc.code(rb)) // 16
        mine, theirs = sorted({k for k, _ in sections(ub)}), sorted({k for k, _ in sections(rb)})
        rec['nvuc_sections'] = mine
        extra, missing = sorted(set(mine) - set(theirs)), sorted(set(theirs) - set(mine))
        optional = OPTIONAL_SECTIONS | (SUBROUTINE_SECTIONS if 58 not in mine else set())
        if extra or set(missing) - optional:
            rec['status'] = 'nvuc sections differ'
            rec['reason'] = f'ours {mine} vs driver {theirs}'
            os.remove(o + '.glvc')
            continue
        if missing:
            rec['sections_not_needed'] = missing
        rec['status'] = 'ok'
        rec['layout'] = {f'{s}:{b}': v['kind'] for (s, b), v in sorted(lay['bindings'].items())}
        maplines.append(f"{model} fnv:{rec['spirv_fnv1a']} @/{rec['glvc']}")
        if not variants:
            namelines.append(f'{model} spv:{name} @/{rec["glvc"]}')
        for x in (o + '.bc', spliced):
            os.remove(x)
    for fn, lines in (('payload.map', maplines), ('payload-byname.map', namelines)):
        with open(os.path.join(out, fn), 'w') as f:
            f.write('# <model> <entry | spv:name | fnv:hex | *> <glvc>; @/ is this directory (air2nvvm-run.sh rewrites it)\n')
            f.write('# built by tools/build_payload.py from a capture; see manifest.json for what was left out and why\n')
            f.write('\n'.join(lines) + '\n')
    json.dump(manifest, open(os.path.join(out, 'manifest.json'), 'w'), indent=1)
    for m in manifest:
        print(f"{m['capture']:<16} {m['entry'] or '?':<16} {m['status']:<18} "
              f"{m.get('instructions', '')!s:>4} {m.get('driver_instructions', '')!s:>4} {m.get('reason', '')[:110]}")


if __name__ == '__main__':
    main()
