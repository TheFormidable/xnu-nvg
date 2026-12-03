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
        out[(d.get('DescriptorSet', 0), d.get('Binding', 0))] = {'var': var, 'class': cls, 'kind': kind, 'readonly': ro}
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
    ssbo, table, own = [], None, stage_set(model)
    for (s, b), r in sorted(lay['bindings'].items()):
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


def check(lay, refl):
    """Every resource the GLVC binds must be one the SPIR-V (hence the pipeline layout) declares."""
    errs = []
    want = {'ssbo': 'ssbo', 'table': 'ubo', 'image': 'image', 'texture': 'handle', 'sampler': 'sampler'}
    for r in refl['resources']:
        k = r['kind']
        if k in ('push', 'shared'):
            if k == 'push' and not lay['push']:
                errs.append('push constants the SPIR-V does not declare')
            continue
        got = lay['bindings'].get((r['set'], r['binding']))
        if not got:
            errs.append(f'{k} at set {r["set"]} binding {r["binding"]}: not in the SPIR-V layout')
        elif want.get(k) != got['kind']:
            errs.append(f'{k} at set {r["set"]} binding {r["binding"]}: the SPIR-V has a {got["kind"]}')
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
