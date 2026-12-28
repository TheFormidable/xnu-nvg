#!/usr/bin/env python3
"""Pack air2nvvm's NVVM module and reflection into a GLVC v4 container NVIDIA's GLVDeserializeGLVC accepts.

usage: air2glvc.py <nvvm.bc> <reflect.json> <out.glvc> [--templates DIR] [--opt NONE|1|2|3]

The YAML starts from a stage template lowered by NVIDIA's own compiler (air2nvvm/templates/{vert,frag,comp,mesh,tese}),
with the epi/glvlo fields the module needs set from the reflection; the type records come from
glvc_records.py in the order air2nvvm wrote !glvc.bindings.
"""
import json
import os
import re
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import glvc_records as G  # noqa: E402

STAGE_TEMPLATE = {'vertex': 'vert', 'fragment': 'frag', 'kernel': 'comp', 'mesh': 'mesh', 'object': 'task'}
MESH_MODE = {'point': 0, 'line': 1, 'triangle': 4}  # epi mode of NVIDIA's mesh lowering (p/l/a.mesh, pb30)


def set_field(y, key, value):
    pat = re.compile(r'^(\s*%s:\s*).*$' % re.escape(key), re.M)
    if not pat.search(y):
        raise SystemExit(f'air2glvc: template has no {key}')
    return pat.sub(lambda m: m.group(1) + str(value), y, count=1)


def records(refl):
    r = G.Records()
    for res in refl['resources']:
        k, g = res['kind'], res['global']
        if k == 'table':
            r.u64_table(g, set_=res['set'], binding=res['binding'], n=res.get('bytes', 0) // 8 or 31)
        elif k == 'texheap':
            r.tex_heap(g, G.depth_type(res['dim']) if res['depth'] else G.texture_type(res['dim'], res['comp'] or 'f'),
                       set_=res['set'], binding=res['binding'], compute=refl['stage'] == 'kernel')
        elif k == 'smpheap':
            r.smp_heap(g, set_=res['set'], binding=res['binding'])
        elif k == 'imgheap':
            r.storage_heap(g, G.image_type(res['dim'], res['comp'] or 'f'), set_=res['set'], binding=res['binding'])
        elif k == 'ssbo':
            r.ssbo_words(g, set_=res['set'], binding=res['binding'], readonly=res.get('readonly', False),
                         half=res.get('comp') == 'f16')
        elif k == 'push':
            r.push_struct(g, n=res['bytes'] // 4, used_mask=res['slot'] or None)
        elif k == 'texture':
            r.texture(g, res['dim'], res['comp'] or 'f', set_=res['set'], binding=res['binding'], depth=res['depth'])
        elif k == 'image':
            r.image(g, res['dim'], res['comp'] or 'f', set_=res['set'], binding=res['binding'])
        elif k == 'sampler':
            r.sampler(g, set_=res['set'], binding=res['binding'])
        elif k == 'input_attachment':  # subpassInput: a handle record without a type id (as NVIDIA writes it)
            r.handle(g, 0, set_=res['set'], binding=res['binding'])
        elif k in ('shared', 'payload'):
            # air2nvvm retypes a block [N x i8] / [N x i16] when it has sub-word stores (comp u8 / u16), else [N x i32]
            unit = {'u8': 1, 'u16': 2}.get(res.get('comp') or '', 4)
            if res['bytes'] % unit:
                raise SystemExit(f'air2glvc: threadgroup block {g} of {res["bytes"]} bytes is not whole {8 * unit}-bit units')
            (r.shared_array if k == 'shared' else r.payload_array)(g, res['bytes'] // unit, elem={1: 'u8', 2: 'u16', 4: 'u32'}[unit], elem_size=unit)
        else:
            raise SystemExit(f'air2glvc: resource kind {k}')
    return r


def pack(bc, refl, templates, opt=None, tess=None):
    t = os.path.join(templates, 'tese' if refl.get('patch') else STAGE_TEMPLATE[refl['stage']])
    hdr = bytearray(open(t + '.hdr', 'rb').read())
    y = open(t + '.yaml', 'rb').read().decode().rstrip('\0')
    u = refl['uses']
    if refl['stage'] in ('kernel', 'mesh', 'object'):
        for k, v in zip(('localSizeX', 'localSizeY', 'localSizeZ'), refl['local_size']):
            y = set_field(y, k, v)
        y = set_field(y, 'usesControlBarrier', 'true' if u['barrier'] else 'false')
        y = set_field(y, 'usesWorkgroupScopedMemory', 'true' if u['shared'] else 'false')
        y = set_field(y, 'usesNumWorkgroups', 'true' if u['num_groups'] else 'false')
    if refl['stage'] == 'mesh':
        m = refl['mesh']
        y = set_field(y, 'outputVertices', m['vertices'])
        y = set_field(y, 'outputPrimitives', m['primitives'])
        y = set_field(y, 'mode', MESH_MODE[m['topology']])
    y = set_field(y, 'usesSubgroupInsts', 'true' if u['subgroup'] else 'false')
    y = set_field(y, 'usesFragmentDiscard', 'true' if u['discard'] else 'false')
    if u.get('cooperative_matrix'):
        y = set_field(y, 'usesCooperativeMatrix', 'true')
    if refl.get('raster_order_groups'):  # fragment shader interlock (air2nvvm's own writer does the same)
        y = set_field(y, 'fsiMode', 'NVFSIPixelInterlockOrdered')
    if refl['stage'] == 'vertex':  # the driver sets it exactly when the SPIR-V reads InstanceIndex (n7g: geometry)
        y = set_field(y, 'usesInstanceIndex', 'true' if u.get('instance') else 'false')
    if refl.get('patch'):
        # a post-tessellation vertex function: the tessellation evaluation template. Spacing and vertex order are pipeline state (Metal's partition mode and
        # winding), not in the AIR: --tess gives them, else the template's (NVTessSpacingEqual, NVVertexOrderCCW)
        modes = {'quad': 7, 'triangle': 4}  # epi mode of NVIDIA's lowering: Quads 7 (n7 080), Triangles 4 (CPU)
        if refl['patch'] not in modes:
            raise SystemExit(f'air2glvc: {refl["patch"]} patch')
        y = set_field(y, 'mode', modes[refl['patch']])
        if tess:
            y = set_field(y, 'tessSpacing', tess[0])
            y = set_field(y, 'vertexOrder', tess[1])
    if opt:
        y = set_field(y, 'glvOptLevel', 'NVVM_OPT_LEVEL_' + opt)
    r = records(refl)
    y = G.with_yaml_lists(y, r)  # its NUL terminator is the first byte of r.tables()
    struct.pack_into('<I', hdr, 4, len(r.recs))
    struct.pack_into('<I', hdr, 8, 2)
    struct.pack_into('<I', hdr, 12, len(bc))
    return bytes(hdr) + y.encode() + r.tables() + bc


def main():
    a = sys.argv[1:]
    if len(a) < 3:
        raise SystemExit(__doc__)
    templates = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'air2nvvm', 'templates')
    opt = None
    if '--templates' in a:
        templates = a[a.index('--templates') + 1]
    if '--opt' in a:
        opt = a[a.index('--opt') + 1]
    tess = a[a.index('--tess') + 1].split(',') if '--tess' in a else None
    bc = open(a[0], 'rb').read()
    refl = json.load(open(a[1]))
    open(a[2], 'wb').write(pack(bc, refl, templates, opt, tess))


if __name__ == '__main__':
    main()
