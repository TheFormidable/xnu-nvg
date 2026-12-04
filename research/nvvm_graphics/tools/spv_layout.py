#!/usr/bin/env python3
"""The descriptor layout a SPIR-V module declares, and the air2nvvm buffer ABI that matches it.

MetalTest's provisional AIR -> SPIR-V route decides per shader how a Metal [[buffer(n)]] reaches the GPU: a storage
buffer at set 0 binding n when it can address it directly, or the buffer-address table at set 0 binding 640 (a
uniform block of u64 addresses) when the kernel needs raw device pointers. The Vulkan pipeline layout the ICD
compiles against is built from that SPIR-V, so a GLVC substituted for it must bind exactly what it declares.

usage: spv_layout.py <module.spv>                 print the layout and the air2nvvm flags as JSON
       spv_layout.py check <module.spv> <reflect.json>
                                                 exit 1 unless every resource air2nvvm bound exists in the SPIR-V
                                                 with the same set, binding and kind

Reads `spirv-dis` output (SPIRV-Tools); nothing is guessed: a construct the check does not know is reported.
"""
import json
import re
import subprocess
import sys

TABLE_BINDING = 640


def disassemble(path):
    return subprocess.run(['spirv-dis', '--raw-id', path], check=True, capture_output=True, text=True).stdout


def layout(path):
    text = disassemble(path)
    deco = {}
    for m in re.finditer(r'OpDecorate (%\w+) (DescriptorSet|Binding) (\d+)', text):
        deco.setdefault(m.group(1), {})[m.group(2)] = int(m.group(3))
    nonwritable = set(re.findall(r'OpDecorate (%\w+) NonWritable', text))
    member_nw = set(re.findall(r'OpMemberDecorate (%\w+) \d+ NonWritable', text))
    ptr_pointee = dict(re.findall(r'(%\w+) = OpTypePointer \w+ (%\w+)', text))
    struct_of = dict(re.findall(r'(%\w+) = OpTypeStruct (.*)', text))
    runtime_arrays = dict(re.findall(r'(%\w+) = OpTypeRuntimeArray (%\w+)', text))
    images = set(re.findall(r'(%\w+) = OpTypeImage', text))
    image_desc = {m.group(1): (m.group(2), m.group(3), m.group(4) == '1', m.group(5) == '1') for m in
                  re.finditer(r'(%\w+) = OpTypeImage (%\w+) (\w+) (\d) \d \d (\d)', text)}
    scalar = {m.group(1): m.group(2) for m in re.finditer(r'(%\w+) = OpType(Float|Int) ', text)}
    signed = set(re.findall(r'(%\w+) = OpTypeInt \d+ 1', text))
    samplers = set(re.findall(r'(%\w+) = OpTypeSampler', text))
    out = {}
    for var, ptr, cls in re.findall(r'(%\w+) = OpVariable (%\w+) (\w+)', text):
        if var not in deco:
            continue
        d = deco[var]
        pointee = ptr_pointee.get(ptr)
        kind = {'StorageBuffer': 'ssbo', 'Uniform': 'ubo'}.get(cls)
        if cls == 'UniformConstant':
            inner = runtime_arrays.get(pointee, pointee)
            kind = 'image' if inner in images else 'sampler' if inner in samplers else 'handle'
            if pointee in runtime_arrays:
                kind += '[]'
        ro = var in nonwritable or (pointee in struct_of and pointee in member_nw)
        e = {'var': var, 'class': cls, 'kind': kind, 'readonly': ro}
        if cls == 'UniformConstant' and runtime_arrays.get(pointee, pointee) in image_desc:
            t, dim, depth, sampled = image_desc[runtime_arrays.get(pointee, pointee)]
            e['image'] = {'dim': dim, 'comp': 'f' if scalar.get(t) == 'Float' else 'i' if t in signed else 'u', 'depth': depth,
                          'sampled': sampled}
        out[(d.get('DescriptorSet', 0), d.get('Binding', 0))] = e
    push = bool(re.search(r'OpVariable %\w+ PushConstant', text))
    names = dict(re.findall(r'OpName (%\w+) "([^"]*)"', text))
    entry = re.search(r'OpEntryPoint \w+ (%\w+)', text)
    return {'entry': names.get(entry.group(1)) if entry else None, 'bindings': out, 'push': push}


def stage_set(model):
    """The descriptor set MetalTest's translator gives a stage's own resources: 1 for fragment (model 4), 0 for the
    others (n7g capture: every vertex and compute binding is in set 0, every fragment one in set 1; set 2 is the
    bindless heap)."""
    return 1 if model == 4 else 0


def buffer_abi(lay, model=5):
    """air2nvvm flags for this layout, or (None, reason) when its resources need what air2nvvm does not emit yet."""
    ssbo, table, own, heap = [], None, stage_set(model), False
    for (s, b), r in sorted(lay['bindings'].items()):
        if (s, b) == (2, 0) and r['kind'] == 'image[]':
            heap = True  # sampled textures in the bindless heap (air2nvvm --tex-heap)
            continue
        if (s, b) == (2, 1) and r['kind'] == 'sampler[]':
            continue  # samplers an argument buffer selects (air2nvvm makes nvmtl.smpheap when it needs it)
        if s != own:
            return None, (f'set {s} binding {b} ({r["kind"]}): bindless descriptor heap' if s == 2 else
                          f'set {s} binding {b} ({r["kind"]}): not the stage\'s own set {own}')
        if b < 32 and r['kind'] == 'ssbo':
            ssbo.append(b)
        elif b == TABLE_BINDING:
            if r['kind'] != 'ubo':
                return None, f'buffer-address table at binding {b} is a {r["kind"]}, not a uniform block'
            table = 'ubo'
        elif b < 32:
            return None, f'buffer binding {b} is a {r["kind"]}'
    flags = ['--ssbo', ','.join(map(str, ssbo))] if ssbo else []
    if heap:
        flags.append('--tex-heap')
    if own:
        flags = ['--set', str(own)] + flags
    return flags, None


def fc_flags(path):
    """air2nvvm --fc for the function constants MetalTest's translator baked into the SPIR-V: a Private variable
    named <constant>.MTL_FC_INIT_<index>_<type> whose initializer is the value the pipeline was built with."""
    text = disassemble(path)
    names = dict(re.findall(r'OpName (%\w+) "[^"]*\.MTL_FC_INIT_(\d+)_\w*"', text))
    consts = {m.group(1): m.group(3) for m in re.finditer(r'(%\w+) = OpConstant(?:True|False)?\b ?(%\w+)? ?(-?[\d.e+]*)', text)}
    for m in re.finditer(r'(%\w+) = OpConstant(True|False) ', text):
        consts[m.group(1)] = '1' if m.group(2) == 'True' else '0'
    vals = []
    for var, init in re.findall(r'(%\w+) = OpVariable %\w+ Private (%\w+)', text):
        if var in names:
            if init not in consts or consts[init] == '':
                raise SystemExit(f'spv_layout: function constant {names[var]} has a non-literal initializer {init}')
            vals.append(f'{names[var]}={consts[init]}')
    return ['--fc', ','.join(vals)] if vals else []


def varyings(path, model):
    """The user varyings of a vertex or tessellation evaluation (models 0 and 2: outputs) or fragment (model 4: inputs)
    SPIR-V: [(location, type)] with type like 'float3', sorted by location; builtins are left out."""
    if model not in (0, 2, 4):
        return []
    text = disassemble(path)
    loc = {v: int(n) for v, n in re.findall(r'OpDecorate (%\w+) Location (\d+)', text)}
    scalar = {}
    for t, w in re.findall(r'(%\w+) = OpTypeFloat (\d+)', text):
        scalar[t] = 'float' if w == '32' else 'half' if w == '16' else f'f{w}'
    for t, w, sg in re.findall(r'(%\w+) = OpTypeInt (\d+) (\d)', text):
        scalar[t] = ('int' if sg == '1' else 'uint') if w == '32' else f'i{w}'
    vec = {t: scalar.get(e, '?') + n for t, e, n in re.findall(r'(%\w+) = OpTypeVector (%\w+) (\d+)', text)}
    types = dict(scalar, **vec)
    ptr = dict(re.findall(r'(%\w+) = OpTypePointer (?:Input|Output) (%\w+)', text))
    want = 'Input' if model == 4 else 'Output'
    out = []
    for var, p, cls in re.findall(r'(%\w+) = OpVariable (%\w+) (\w+)', text):
        if cls == want and var in loc:
            out.append((loc[var], types.get(ptr.get(p), '?')))
    return sorted(out)


def air_varyings(ll_text, entry, model):
    """The varyings of an AIR function from its metadata: [(link key, type name)] in declaration order (vertex
    outputs of the return struct, fragment inputs among the arguments)."""
    md = dict(re.findall(r'^!(\d+) = (?:distinct )?!\{(.*)\}$', ll_text, re.M))
    for k, v in md.items():
        m = re.search(r'@%s, !(\d+), !(\d+)(?:, !\d+)?$' % re.escape(entry), v)  # a third node: [[patch]]
        if m:
            break
    else:
        return None
    lst = md[m.group(2) if model == 4 else m.group(1)]
    tag = 'air.fragment_input' if model == 4 else 'air.vertex_output'
    out = []
    for ref in re.findall(r'!(\d+)', lst):
        e = md.get(ref, '')
        if f'!"{tag}"' in e:
            key = re.search(r'!"%s", !"([^"]+)"' % re.escape(tag), e).group(1)
            ty = re.search(r'!"air.arg_type_name", !"([^"]+)"', e).group(1)
            out.append((key, ty))
    return out


# Functions whose varyings of one type are placed by declaration order (the k-th AIR varying of a type at the k-th
# SPIR-V location of that type), each checked against the driver's own SASS of the MetalTest SPIR-V (n7g capture):
#   geometry: AST.96 a[0x80] stores the normalize() result (n), AST.96 a[0x90] the Obj.tint loaded at +0x10;
#   geometryFrag: a[0x80..0x88] is the vector it normalizes (n), a[0x90..0x98] the factor (tint).
# The SPIR-V has no names for them, so for any other function an ambiguous type stays unresolved.
ORDER_CONFIRMED = {'geometry', 'geometryFrag'}


# a tessellation evaluation stage's pipeline state, as the SPIR-V declares it (execution modes) and the driver's GLVC
# epi carries it: n7 capture 080 (Quads, SpacingEqual, VertexOrderCcw), and NVIDIA's lowering on the CPU of GLSL
# evaluation shaders with the other spacings, the other order and triangles. A value not in these maps is refused.
TESS_SPACING = {'SpacingEqual': 'NVTessSpacingEqual', 'SpacingFractionalOdd': 'NVTessSpacingFractionalOdd',
                'SpacingFractionalEven': 'NVTessSpacingFractionalEven'}
TESS_ORDER = {'VertexOrderCcw': 'NVVertexOrderCCW', 'VertexOrderCw': 'NVVertexOrderCW'}
TESS_PATCH = {'Quads': 'quad', 'Triangles': 'triangle'}


def tess_flags(spv_path, ll_text, entry):
    """air2glvc --tess for a tessellation evaluation SPIR-V, after checking it against the AIR function: the same
    patch kind on both sides, and the control-point inputs at the AIR fields' locations. (None, reason) otherwise."""
    text = disassemble(spv_path)
    modes = set(re.findall(r'OpExecutionMode %\w+ (\w+)', text))
    kind = [TESS_PATCH[m] for m in modes if m in TESS_PATCH]
    air_kind = re.search(r'!"air.patch", !"(\w+)"', ll_text)  # the entry's [[patch]] node (a module has one)
    if len(kind) != 1 or not air_kind or air_kind.group(1) != kind[0]:
        return None, f'patch kind: SPIR-V {sorted(modes)}, AIR {air_kind.group(1) if air_kind else None}'
    sp = [TESS_SPACING[m] for m in modes if m in TESS_SPACING]
    od = [TESS_ORDER[m] for m in modes if m in TESS_ORDER]
    if len(sp) != 1 or len(od) != 1:
        return None, f'tessellation spacing or vertex order not one of those measured: {sorted(modes)}'
    loc = {v: int(n) for v, n in re.findall(r'OpDecorate (%\w+) Location (\d+)', text)}
    ins = sorted(loc[v] for v, _ in re.findall(r'(%\w+) = OpVariable (%\w+) Input', text) if v in loc)
    md = dict(re.findall(r'^!(\d+) = (?:distinct )?!\{(.*)\}$', ll_text, re.M))
    cp = []
    for k, v in md.items():
        if re.search(r'@%s, !(\d+), !(\d+), !(\d+)$' % re.escape(entry), v):
            for ref in re.findall(r'!(\d+)', md[re.search(r', !(\d+), !\d+$', v).group(1)]):
                e = md.get(ref, '')
                if '!"air.patch_control_point_input"' in e:
                    for f in re.findall(r'!(\d+)', e):
                        m = re.search(r'!"air.location_index", i32 (\d+)', md.get(f, ''))
                        if m:
                            cp.append(int(m.group(1)))
    if sorted(cp) != ins:
        return None, f'control-point inputs: SPIR-V locations {ins}, AIR {sorted(cp)}'
    return ['--tess', f'{sp[0]},{od[0]}'], None


def link_flags(spv_path, ll_text, entry, model):
    """air2nvvm --link for a vertex/fragment shader: each AIR varying gets the SPIR-V location of the one varying
    of the same type. (None, reason) when the SPIR-V cannot tell (two varyings of one type: the translator's names
    are not in the SPIR-V) or the two sides do not have the same varyings."""
    if model not in (0, 2, 4):
        return [], None
    sv, av = varyings(spv_path, model), air_varyings(ll_text, entry, model)
    if av is None:
        return None, f'no AIR metadata for {entry}'
    if sorted(t for _, t in sv) != sorted(t for _, t in av):
        return None, f'varyings differ: SPIR-V {sv} vs AIR {av}'
    pairs = []
    for key, ty in av:
        locs = [n for n, t in sv if t == ty]
        if len(locs) != 1 and entry in ORDER_CONFIRMED:
            # declaration order among the varyings of this type, ascending location (see ORDER_CONFIRMED)
            same = [k for k, t in av if t == ty]
            locs = [sorted(locs)[same.index(key)]]
        if len(locs) != 1:
            return None, f'{len(locs)} SPIR-V varyings of type {ty}: the location of {key} is not determinable'
        pairs.append(f'{key}={locs[0]}')
    return (['--link', ','.join(pairs)] if pairs else []), None


def check(lay, refl):
    """Every resource the GLVC binds must be one the SPIR-V (hence the pipeline layout) declares."""
    errs = []
    want = {'ssbo': 'ssbo', 'table': 'ubo', 'image': 'image', 'texture': 'handle', 'sampler': 'sampler', 'texheap': 'image[]', 'smpheap': 'sampler[]'}
    for r in refl['resources']:
        k = r['kind']
        if k in ('push', 'shared'):
            if k == 'push' and not lay['push']:
                errs.append('push constants the SPIR-V does not declare')
            continue
        got = lay['bindings'].get((r['set'], r['binding']))
        if not got:
            errs.append(f'{k} at set {r["set"]} binding {r["binding"]}: not in the SPIR-V layout')
        elif k == 'texture' and got['kind'] == 'image' and got.get('image', {}).get('sampled') and got['image']['dim'] == 'Buffer':
            pass  # texture_buffer read: a uniform texel buffer, OpTypeImage Buffer Sampled=1 (the driver's record: 0xb3, ours)
        elif want.get(k) != got['kind']:
            errs.append(f'{k} at set {r["set"]} binding {r["binding"]}: the SPIR-V has a {got["kind"]}')
        elif k == 'texheap' and got.get('image') and (
                {'2d': '2D', '3d': '3D', 'cube': 'Cube', '1d': '1D', 'buffer': 'Buffer'}.get(r['dim'].replace('array', '').replace('ms', '')) != got['image']['dim']
                or r['comp'] != got['image']['comp']):
            errs.append(f'texture heap of {r["dim"]} {r["comp"]}: the SPIR-V heap holds {got["image"]}')
        elif k == 'ssbo' and r.get('readonly') != got['readonly']:
            errs.append(f'ssbo at binding {r["binding"]}: readonly {r.get("readonly")} vs NonWritable {got["readonly"]}')
    return errs


def main():
    a = sys.argv[1:]
    if not a:
        raise SystemExit(__doc__)
    if a[0] == 'check':
        lay = layout(a[1])
        errs = check(lay, json.load(open(a[2])))
        for e in errs:
            print('spv_layout:', e)
        sys.exit(1 if errs else 0)
    lay = layout(a[0])
    flags, why = buffer_abi(lay)
    print(json.dumps({'entry': lay['entry'], 'push': lay['push'],
                      'bindings': {f'{s}:{b}': v for (s, b), v in sorted(lay['bindings'].items())},
                      'air2nvvm_flags': flags, 'unsupported': why}, indent=1))


if __name__ == '__main__':
    main()
