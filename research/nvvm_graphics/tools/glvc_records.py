#!/usr/bin/env python3
"""GLVC v4 resource records (264 bytes = 66 little-endian u32 words), gpucomp 620.70.06, SOLID mode 3.

Written from scratch from what NVIDIA's own lowering emits (see results/620.70.06-sm120/records/catalog.json,
produced by tools/records_catalog.py), not from any other project's code.

Layout of the tables blob that sits between the YAML and the bitcode:
    u8 0 (the YAML's NUL terminator) | nTypeRecords x 264 B | nBindingRecords x 264 B (2 here)

Word meanings established so far (a record is a node of the interface type tree):
     0 record index (its own position)      1 composite kind: 1 a struct (members follow), 2 an array (element follows)
     2 flags: low bits = class, 0x100000 a variable (a root bound to a !glvc.bindings global),
              0x400000 statically used, 0x2000000 read-only (storage buffers)
    10 member index in the parent block      12 binding (descriptor)   13 member byte offset
    16 9 on stage outputs                    19 member byte offset (0xffffffff when not a member)
    21 descriptor set (0xffffffff for push constants and stage I/O)
    22 allocation size (an array element's: its stride)   23 natural size of a scalar/vector/handle
    26 member count of a block, length of an array      30 length of an array
    34 type id (scalar/vector/image/sampler)            35 0xffffffff, 0 for push constants
Word 2 class bits: 0x1 handle (sampled image, sampler, storage image), 0x4 stage output, 0x11 uniform block,
0x201 uniform block member, 0x18 storage block, 0x208 storage member, 0x2010 push block, 0x2200 push member,
0x20000 workgroup (threadgroup) memory; 0x20000000 is added where a double is involved.
Scalar type ids: bool 0x01, then i8 0x05 u8 0x09 i16 0x0d u16 0x11 i32 0x15 u32 0x19 i64 0x1d u64 0x21
f16 0x25 f32 0x29 f64 0x2d, an N-component vector adds N-1 (uint3 0x1b, float4 0x2c).

The !glvc.bindings node lists one entry per type record (the variable's global, or null), and the YAML
`valueBindings` lists the indices of the non-null ones. `TypeIdBindings`/`TypeIdBindingsTIDs` can be empty.

usage: glvc_records.py verify <catalog.json>        rebuild every catalogued case and compare byte for byte
       glvc_records.py types                         print the type-id table
"""
import json
import struct
import sys

FF = 0xffffffff
WORDS = 66
DEFAULT_FF = (14, 15, 17, 18, 19, 20, 24, 35, 36, 45, 51)

USED, VAR, READONLY = 0x400000, 0x100000, 0x2000000
CLS_HANDLE, CLS_OUTPUT = 0x1, 0x4
CLS_UBO, CLS_UBO_MEMBER = 0x11, 0x201
CLS_SSBO, CLS_SSBO_MEMBER = 0x18, 0x208
CLS_PUSH, CLS_PUSH_MEMBER = 0x2010, 0x2200

SCALAR_BASE = {'bool': 0x01, 'i8': 0x05, 'u8': 0x09, 'i16': 0x0d, 'u16': 0x11, 'i32': 0x15, 'u32': 0x19,
               'i64': 0x1d, 'u64': 0x21, 'f16': 0x25, 'f32': 0x29, 'f64': 0x2d}
CLS_SHARED = 0x20000


def scalar_type(name, n=1):
    return SCALAR_BASE[name] + n - 1


TY_U32, TY_UVEC4, TY_I64, TY_VEC4 = scalar_type('u32'), scalar_type('u32', 4), scalar_type('u64'), scalar_type('f32', 4)
TY_SAMPLER = 0x8b
# dimension order shared by sampled images, storage images and depth images
DIMS = ['1d', '2d', '3d', 'cube', 'rect', '2dms', 'buffer', '1darray', '2darray', 'cubearray', '2dmsarray']
TEX_BASE = {'f': 0xad, 'i': 0xb8, 'u': 0xc3}      # sampled image (texture2d<float> -> 0xae)
IMG_BASE = {'f': 0x8c, 'i': 0x97, 'u': 0xa2}      # storage image (access::write / read_write)
DEPTH_BASE = 0x6e                                  # depth image (depth2d -> 0x6f); order below
DEPTH_DIMS = ['1d', '2d', 'cube', 'rect', '1darray', '2darray', 'cubearray']


def texture_type(dim, comp='f'):
    return TEX_BASE[comp] + DIMS.index(dim)


def image_type(dim, comp='f'):
    return IMG_BASE[comp] + DIMS.index(dim)


def depth_type(dim):
    return DEPTH_BASE + DEPTH_DIMS.index(dim)


def blank(idx):
    w = [0] * WORDS
    for i in DEFAULT_FF:
        w[i] = FF
    w[0] = idx
    return w


class Records:
    """Builds the type-record list, the matching !glvc.bindings entries and the YAML valueBindings."""

    def __init__(self):
        self.recs, self.globals = [], []

    def _add(self, w, glob=None):
        self.recs.append(w)
        self.globals.append(glob)
        return w

    def _next(self):
        return len(self.recs)

    def u64_table(self, glob, set_=0, binding=640, n=31, storage=False, readonly=True, used=True):
        """The Metal buffer-address table: a block holding uint64_t a[n], stride 8 (scalar/std430)."""
        u = USED if used else 0
        cls, mcls = (CLS_SSBO, CLS_SSBO_MEMBER) if storage else (CLS_UBO, CLS_UBO_MEMBER)
        ro = READONLY if (storage and readonly) else 0
        b = blank(self._next())
        b[1], b[2], b[12], b[21], b[22], b[26] = 1, VAR | u | ro | cls, binding, set_, 8 * n, 1
        self._add(b, glob)
        m = blank(self._next())
        m[1], m[2], m[12], m[21], m[22], m[26], m[30], m[19] = 2, u | ro | mcls, binding, set_, 8 * n, n, n, 0
        self._add(m)
        e = blank(self._next())
        e[2], e[12], e[21], e[22], e[23], e[34] = u | ro | mcls, binding, set_, 8, 8, TY_I64
        self._add(e)

    def ssbo_words(self, glob, set_=0, binding=0, readonly=False, used=True, half=False):
        """A storage buffer { uint v[]; } (a runtime array, std430): MetalTest's SPIR-V route binds a Metal buffer it
        addresses directly this way, at set 0 binding n. Byte-identical to NVIDIA's records for GLSL
        `layout(binding=n, std430) [readonly] buffer B { uint v[]; }`.
        half: { half v[]; } instead, for a buffer air2nvvm stores halfwords to: the compiler places an access-chain
        element by the stride these records give (a uint block stored halfword n at byte 4n), the same element words
        (stride 2, size 2, type f16) as NVIDIA's own records for MetalTest's tessFactors (n7 capture 078)."""
        u = USED if used else 0
        ro = READONLY if readonly else 0
        size, ty = (2, scalar_type('f16')) if half else (4, TY_U32)
        b = blank(self._next())
        b[1], b[2], b[12], b[21], b[22], b[26] = 1, VAR | u | ro | CLS_SSBO, binding, set_, size, 1
        self._add(b, glob)
        m = blank(self._next())
        m[1], m[2], m[12], m[21], m[22], m[26], m[30], m[19] = 2, u | ro | 0x40 | CLS_SSBO_MEMBER, binding, set_, size, 1, 1, 0
        self._add(m)
        e = blank(self._next())
        e[2], e[12], e[21], e[22], e[23], e[34] = u | ro | CLS_SSBO_MEMBER, binding, set_, size, size, ty
        self._add(e)

    def push_words(self, glob, n=12, used=True):
        """Push constants as uint w[n] (the NVMTL kernel grid is 12 words = 48 bytes)."""
        u = USED if used else 0
        b = blank(self._next())
        b[1], b[2], b[12], b[21], b[35], b[22], b[26] = 1, VAR | u | CLS_PUSH, 0, FF, 0, 4 * n, 1
        self._add(b, glob)
        m = blank(self._next())
        m[1], m[2], m[12], m[21], m[35], m[22], m[26], m[30], m[19] = 2, u | CLS_PUSH_MEMBER, 0, FF, 0, 4 * n, n, n, 0
        self._add(m)
        e = blank(self._next())
        e[2], e[12], e[21], e[35], e[22], e[23], e[34] = u | CLS_PUSH_MEMBER, 0, FF, 0, 4, 4, TY_U32
        self._add(e)

    def push_struct(self, glob, n=12, used_mask=None, used=True):
        """Push constants as a block of n uint members (MetalTest's metal2vulkan_dispatch_region), records as NVIDIA's
        SPIR-V lowering writes them: the block, then one record per member (index, byte offset; "used" on the members
        read). Word 29 of a member, the location the ICD assigns it, is left to the resolve step (glvc_resolve.py)."""
        u = USED if used else 0
        b = blank(self._next())
        b[1], b[2], b[12], b[21], b[35], b[22], b[26] = 1, VAR | u | CLS_PUSH, 0, FF, 0, 4 * n, n
        self._add(b, glob)
        for i in range(n):
            m = blank(self._next())
            mu = USED if (used_mask is None or used_mask >> i & 1) else 0
            m[2], m[10], m[13], m[19], m[21], m[22], m[23], m[26], m[34], m[35] = \
                mu | CLS_PUSH_MEMBER, i, 4 * i, 4 * i, FF, 4, 4, 1, TY_U32, 0
            self._add(m)

    def shared_array(self, glob, count, elem='u32', elem_size=4, stride=None, used=True):
        """Threadgroup memory as an array: air2nvvm retypes every threadgroup allocation to [count x u32] and reaches it
        through NVIDIA's access chain on 32-bit words. Array word 31 and element word 26 are left 0: the ICD writes
        them when it lowers its own SPIR-V (glvc_splice.py copies them from the driver's GLVC of the same shader)."""
        u = USED if used else 0
        stride = stride or elem_size
        a = blank(self._next())
        a[1], a[2], a[12], a[21], a[22], a[26], a[30] = 2, VAR | u | CLS_SHARED, FF, FF, stride * count, count, count
        self._add(a, glob)
        e = blank(self._next())
        e[2], e[12], e[21], e[22], e[23], e[34] = u | CLS_SHARED, FF, FF, stride, elem_size, scalar_type(elem)
        self._add(e)

    def payload_array(self, glob, count, elem='u32', elem_size=4):
        """A task payload (Metal [[payload]] of an object or mesh function, NVIDIA's taskPayloadSharedEXT): the records
        NVIDIA's lowering gives a uint[N] payload (pb37, CPU lowerings of task and mesh), a threadgroup array of class 0
        with word 3 = 0x80, and on the element the placement the ICD gives payload members after Lower (pb35's ICD GLVCs:
        word 26 = 5, word 29 = 0x20 + offset, past the task header): the array at 0x20."""
        a = blank(self._next())
        a[1], a[2], a[3], a[12], a[21], a[22], a[26], a[30] = 2, VAR | USED, 0x80, FF, FF, elem_size * count, count, count
        self._add(a, glob)
        e = blank(self._next())
        e[2], e[3], e[12], e[21], e[22], e[23], e[26], e[29], e[34] = USED, 0x80, FF, FF, elem_size, elem_size, 5, 0x20, scalar_type(elem)
        self._add(e)

    def handle(self, glob, type_id, set_, binding, used=True):
        w = blank(self._next())
        w[2], w[12], w[21], w[22], w[23], w[34] = VAR | (USED if used else 0) | CLS_HANDLE, binding, set_, 4, 4, type_id
        return self._add(w, glob)

    def texture(self, glob, dim, comp='f', set_=0, binding=32, used=True, depth=False):
        return self.handle(glob, depth_type(dim) if depth else texture_type(dim, comp), set_, binding, used)

    def image(self, glob, dim, comp='f', set_=0, binding=480, used=True):
        return self.handle(glob, image_type(dim, comp), set_, binding, used)

    def sampler(self, glob, set_=0, binding=160, used=True):
        return self.handle(glob, TY_SAMPLER, set_, binding, used)

    def tex_heap(self, glob, type_id, set_=2, binding=0, used=True, compute=True):
        """MetalTest's bindless heap of one image type: `image[]` (a runtime array of handles) at set 2 binding 0. The
        array record (class 0x41 = 0x40 | handle, length 1 as NVIDIA writes a runtime array) and its element (the
        handle). Words the ICD resolves (26-29 and 38-44 of the element, 31 of the array) are left to the resolve step.
        The element's words 30, 32 and 37 are resolved too but are in neither splice: they are written here as every
        driver compile of this heap has them (n7g, 28 of 28: 0x2000 = the image descriptors' byte offset in the heap,
        1 in compute and 0 in fragment, 0x100). Without 0x2000 ours reads the heap 0x800 entries too low."""
        u = USED if used else 0
        a = blank(self._next())
        a[1], a[2], a[12], a[21], a[22], a[26], a[30] = 2, VAR | u | 0x40 | CLS_HANDLE, binding, set_, 4, 1, 1
        self._add(a, glob)
        e = blank(self._next())
        e[2], e[12], e[21], e[22], e[23], e[34] = u | CLS_HANDLE, binding, set_, 4, 4, type_id
        e[30], e[32], e[37] = 0x2000, 1 if compute else 0, 0x100
        self._add(e)

    def storage_heap(self, glob, type_id, set_=2, binding=2, used=True):
        """NVGMetal's storage-image heap (set 2 binding 2): what the ICD's lowering of `uimage2D hi[]` writes there
        (pb41sto, GPU, 14-dic): tex_heap's records with element word 30 = 0x82000 (the storage descriptors' offset, the
        layout's word 19) and no word 32; 26-29 and 38-44 are left to the resolve step."""
        u = USED if used else 0
        a = blank(self._next())
        a[1], a[2], a[12], a[21], a[22], a[26], a[30] = 2, VAR | u | 0x40 | CLS_HANDLE, binding, set_, 4, 1, 1
        self._add(a, glob)
        e = blank(self._next())
        e[2], e[12], e[21], e[22], e[23], e[34] = u | CLS_HANDLE, binding, set_, 4, 4, type_id
        e[30], e[37] = 0x82000, 0x100
        self._add(e)

    def smp_heap(self, glob, set_=2, binding=1, used=True):
        """MetalTest's sampler heap: `sampler[]` at set 2 binding 1, which argument buffers index (n7g argumentOracle).
        The array record is tex_heap's; the element is a sampler handle with word 37 = 0x100 as the driver's record has
        it (no 30/32, unlike the image heap); 26-29 and 38-44 are left to the resolve step."""
        u = USED if used else 0
        a = blank(self._next())
        a[1], a[2], a[12], a[21], a[22], a[26], a[30] = 2, VAR | u | 0x40 | CLS_HANDLE, binding, set_, 4, 1, 1
        self._add(a, glob)
        e = blank(self._next())
        e[2], e[12], e[21], e[22], e[23], e[34] = u | CLS_HANDLE, binding, set_, 4, 4, TY_SAMPLER
        e[37] = 0x100
        self._add(e)

    def output_vec4(self, glob, used=True):
        """A stage output variable as the SPIR-V lowering emits it (air2nvvm writes outputs with intrinsics
        instead and needs none of these)."""
        w = blank(self._next())
        w[2], w[12], w[16], w[21], w[22], w[23], w[34] = VAR | (USED if used else 0) | CLS_OUTPUT, FF, 9, FF, 16, 16, TY_VEC4
        return self._add(w, glob)

    @staticmethod
    def binding_records():
        """The two trailing binding records, identical in every module seen."""
        a, b = blank(0), blank(0)
        for w in (a, b):
            w[10], w[12], w[13], w[16], w[21] = FF, FF, FF, 0, FF
        a[1], a[2], a[26] = 2, 0x40, 1
        b[22] = 1
        return [a, b]

    def tables(self):
        out = bytearray(b'\0')
        for w in self.recs + self.binding_records():
            out += struct.pack('<66I', *w)
        return bytes(out)

    def value_bindings(self):
        return [i for i, g in enumerate(self.globals) if g is not None]

    def yaml_lists(self):
        vb = ', '.join(str(i) for i in self.value_bindings())
        return f'valueBindings:   [ {vb} ]\nTypeIdBindings:  [ ]\nTypeIdBindingsTIDs: [ ]\n'

    def bindings_md(self, ty_of):
        """!glvc.bindings operand list; ty_of(global) gives its LLVM pointer type text."""
        return ', '.join('null' if g is None else f'{ty_of(g)} @{g}' for g in self.globals)


def with_yaml_lists(yaml_text, recs):
    """Replace the three binding lists at the end of a template's YAML."""
    lines = [l for l in yaml_text.split('\n') if not l.startswith(('valueBindings', 'TypeIdBindings'))]
    i = lines.index('...')
    return '\n'.join(lines[:i]) + '\n' + recs.yaml_lists() + '\n'.join(lines[i:])


# ---- verification against NVIDIA's own records ----------------------------------------------------------------------

def spec_for(name):
    """The Records a catalog case must produce, in NVIDIA's order (outputs where the SPIR-V had them)."""
    r = Records()
    if name.startswith('tbl_'):
        storage = 'ssbo' in name
        if name == 'tbl_ubo_std140_s0':
            return None  # std140 pads the u64 array to 16 bytes; the Metal table is never laid out that way
        if name == 'tbl_ssbo_rw':
            r.output_vec4('o')
        r.u64_table('t', set_=1 if name.endswith('_s1') else 0, storage=storage, readonly=not name.endswith('_rw'))
        if name != 'tbl_ssbo_rw':
            r.output_vec4('o')
        return r
    if name.startswith('pc_u12'):
        r.push_words('p'); r.output_vec4('o'); return r
    if name == 'tex_unused':
        r.texture('t', '2d', binding=33, used=False); r.output_vec4('o'); return r
    gl = {'1D': '1d', '2D': '2d', '3D': '3d', 'Cube': 'cube', '1DArray': '1darray', '2DArray': '2darray',
          'CubeArray': 'cubearray', '2DMS': '2dms', '2DMSArray': '2dmsarray', 'Buffer': 'buffer'}
    if name.startswith('tex_'):
        t = name[4:]
        comp = 'i' if t.startswith('itexture') else 'u' if t.startswith('utexture') else 'f'
        dim = gl[t.split('texture', 1)[1]]
        if dim in ('cube', 'cubearray'):
            r.sampler('s', binding=165)
        r.texture('t', dim, comp, binding=37); r.output_vec4('o'); return r
    if name in ('sampler', 'sampler_shadow'):
        r.sampler('s', binding=165); r.texture('t', '2d', binding=37, depth=name.endswith('shadow')); r.output_vec4('o')
        return r
    if name.startswith('shadow_'):
        r.sampler('s', binding=165); r.texture('t', gl[name.split('texture', 1)[1]], binding=37, depth=True)
        r.output_vec4('o'); return r
    if name.startswith('img_'):
        if name in ('img_r32ui_atomic', 'img_rw_load'):
            r.image('im', '2d', 'u' if 'r32ui' in name else 'f', binding=482); r.output_vec4('o'); return r
        t = name.split('_')[1]
        comp = 'i' if t.startswith('iimage') else 'u' if t.startswith('uimage') else 'f'
        r.output_vec4('o'); r.image('im', gl[t.split('image', 1)[1]], comp, binding=482); return r
    return None


SHARED_SEEN = [  # from a GLSL `shared T sh[16]` lowered by NVIDIA (tools/records_catalog)
    (('u32', 4, 4), '0:4 1:2 2:520000 22:40 26:10 30:10', '0:5 2:420000 22:4 23:4 34:19'),
    (('u32', 12, 16, 3), '0:4 1:2 2:520000 22:100 26:10 30:10', '0:5 2:420000 22:10 23:c 34:1b'),
    (('u8', 1, 1), '0:4 1:2 2:520000 22:10 26:10 30:10', '0:5 2:420000 22:1 23:1 34:9'),
]


def verify_shared():
    bad = 0
    for (elem, size, stride, *n), *want in SHARED_SEEN:
        r = Records()
        r.recs, r.globals = [blank(i) for i in range(4)], [None] * 4
        r.shared_array('sh', 16, elem, size, stride)
        if n:
            r.recs[5][34] = scalar_type(elem, n[0])
        got = [' '.join(f'{j}:{v:x}' for j, v in enumerate(w) if v not in (0, FF)) for w in r.recs[4:]]
        if got != want:
            bad += 1
            print('MISMATCH shared', elem, got, want)
    return bad


def verify(cat):
    ok = bad = skip = 0
    for name, case in sorted(cat.items()):
        r = spec_for(name) if case else None
        if r is None:
            skip += 1
            continue
        want = [list(x) for x in case['recs']]
        diffs = []
        if len(want) != len(r.recs):
            diffs.append(f'{len(r.recs)} records, NVIDIA has {len(want)}')
        for i, (a, b) in enumerate(zip(r.recs, want)):
            d = [f'w{j}: {a[j]:x} != {b[j]:x}' for j in range(WORDS) if a[j] != b[j]]
            if d:
                diffs.append(f'rec{i}: ' + ', '.join(d))
        if [list(x) for x in case['brecs']] != r.binding_records():
            diffs.append('binding records differ')
        nv = [int(x) for x in case['valueBindings'].split('[')[1].split(']')[0].split(',') if x.strip()]
        if nv != r.value_bindings():
            diffs.append(f'valueBindings {r.value_bindings()} != {nv}')
        if case['globals'] and [g for g in r.globals if g] != case['globals'] and \
                sorted(g for g in r.globals if g) != sorted(case['globals']):
            diffs.append(f'globals {r.globals} != {case["globals"]}')
        if diffs:
            bad += 1
            print(f'MISMATCH {name}: ' + '; '.join(diffs))
        else:
            ok += 1
    sb = verify_shared()
    print(f'{ok} identical, {bad} different, {skip} not covered; shared arrays: {len(SHARED_SEEN) - sb} identical')
    return bad == 0 and sb == 0


if __name__ == '__main__':
    if len(sys.argv) >= 3 and sys.argv[1] == 'verify':
        sys.exit(0 if verify(json.load(open(sys.argv[2]))) else 1)
    elif len(sys.argv) >= 2 and sys.argv[1] == 'types':
        for c in 'fiu':
            print(c, 'texture', {d: hex(texture_type(d, c)) for d in DIMS})
            print(c, 'image  ', {d: hex(image_type(d, c)) for d in DIMS})
        print('depth', {d: hex(depth_type(d)) for d in DEPTH_DIMS}, 'sampler', hex(TY_SAMPLER))
    else:
        raise SystemExit(__doc__)
