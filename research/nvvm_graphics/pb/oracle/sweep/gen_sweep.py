#!/usr/bin/env python3
"""pb42's compute and graphics variants (GLSL) for layout_oracle.c's sweep mode: one factor at a time against NVGMetal's
fixed layouts, so the S3 state words that follow a kernel's resources (pb41: 0x30, 0x34, 0x64, 0x68, 0x2dc; 0x5c in a
fragment stage) can be fitted. Writes <name>.comp / .vert / .frag here and sweep.txt (name, kind, factors).
Factors of a compute variant: ubo (reads the address table at set 0 binding 640), bda (stores through a buffer device
address: from the table with ubo, else from push words 0-1), tex/smp (sampled textures at 32+n / samplers at 160+n,
sampled together, or texelFetch with tex and no smp), img (r32ui storage textures at 480+n), heap (set 2 bindings),
base (the first n of the band)."""
import os

H = ('#version 450\n#extension GL_EXT_buffer_reference : require\n#extension GL_EXT_shader_explicit_arithmetic_types_int64 : require\n'
     '#extension GL_EXT_scalar_block_layout : require\n#extension GL_EXT_nonuniform_qualifier : require\n#extension GL_EXT_samplerless_texture_functions : require\n')
PUSH = 'layout(push_constant) uniform R { uint r0, r1, r2, r3, r4, r5, r6, r7, r8, r9, r10, r11; };\n'


def comp(ubo=1, bda=1, tex=0, smp=0, img=0, heap=(), base=0, local=64):
    s = H + f'layout(local_size_x = {local}) in;\n' + PUSH
    s += 'layout(buffer_reference, scalar) buffer U { uint v[]; };\n'
    if ubo:
        s += 'layout(set = 0, binding = 640, scalar) uniform T { uint64_t t[31]; };\n'
    for i in range(tex):
        s += f'layout(set = 0, binding = {32 + base + i}) uniform texture2D tx{i};\n'
    for i in range(smp):
        s += f'layout(set = 0, binding = {160 + base + i}) uniform sampler sm{i};\n'
    for i in range(img):
        s += f'layout(set = 0, binding = {480 + base + i}, r32ui) uniform uimage2D im{i};\n'
    decl = {0: 'uniform texture2D ht[]', 1: 'uniform sampler hs[]', 2: 'layout(r32ui) uniform uimage2D hi[]',
            3: 'uniform textureBuffer hu[]', 4: 'layout(r32ui) uniform uimageBuffer hb[]'}
    for b in heap:
        d = decl[b]
        if d.startswith('layout('):
            s += f'layout(set = 2, binding = {b}, ' + d[len('layout('):] + ';\n'
        else:
            s += f'layout(set = 2, binding = {b}) {d};\n'
    s += 'void main() {\n    uint g = gl_GlobalInvocationID.x + r3;\n    if (g >= r0) return;\n    uint acc = g;\n'
    if ubo:
        s += '    acc += uint(t[2]);\n'
    for i in range(tex):
        if smp:
            s += f'    acc += floatBitsToUint(textureLod(sampler2D(tx{i}, sm{i % smp}), vec2(float(g & 63u) / 64.0, 0.5), 0.0).x);\n'
        else:
            s += f'    acc += floatBitsToUint(texelFetch(tx{i}, ivec2(g & 63u, 0), 0).x);\n'
    for i in range(img):
        s += f'    acc += imageLoad(im{i}, ivec2(g & 63u, 0)).x;\n    imageStore(im{i}, ivec2(g & 63u, 1), uvec4(acc));\n'
    if 0 in heap:
        si = 'hs[nonuniformEXT(r5)]' if 1 in heap else None
        s += (f'    acc += floatBitsToUint(textureLod(sampler2D(ht[nonuniformEXT(r4)], {si}), vec2(0.5), 0.0).x);\n' if si
              else '    acc += floatBitsToUint(texelFetch(ht[nonuniformEXT(r4)], ivec2(g & 7u, 0), 0).x);\n')
    if 2 in heap:
        s += '    acc += imageLoad(hi[nonuniformEXT(r4)], ivec2(g & 7u, 0)).x;\n    imageStore(hi[nonuniformEXT(r4)], ivec2(g & 7u, 1), uvec4(acc));\n'
    if 3 in heap:
        s += '    acc += floatBitsToUint(texelFetch(hu[r5], int(g)).y);\n'
    if 4 in heap:
        s += '    imageStore(hb[r5], int(g), uvec4(acc));\n'
    if bda:
        s += ('    U o = U(t[1]);\n' if ubo else '    U o = U(uint64_t(r1) << 32 | uint64_t(r2));\n') + '    o.v[g] = acc;\n'
    elif not img and 2 not in heap and 4 not in heap:
        raise SystemExit('a variant needs a store')
    return s + '}\n'


VS = H + PUSH + '''layout(location = 0) out vec4 col;
void main() { col = vec4(float(gl_VertexIndex)); gl_Position = vec4(float(gl_VertexIndex & 1), float(gl_VertexIndex >> 1), 0.0, 1.0); }
'''


def frag(ubo=0, bda=0, tex=0, img=0):
    s = H + PUSH + 'layout(buffer_reference, scalar) buffer U { vec4 v[]; };\n'
    if ubo:
        s += 'layout(set = 1, binding = 640, scalar) uniform T { uint64_t t[31]; };\n'
    if tex:
        s += 'layout(set = 1, binding = 32) uniform texture2D tx;\nlayout(set = 1, binding = 160) uniform sampler sm;\n'
    if img:
        s += 'layout(set = 1, binding = 480, r32ui) uniform uimage2D im;\n'
    s += 'layout(location = 0) in vec4 col;\nlayout(location = 0) out vec4 o;\nvoid main() {\n    vec4 c = col;\n'
    if ubo and not bda:
        s += '    c.x += float(uint(t[3]));\n'
    if bda:
        s += '    U a = U(t[2]);\n    c += a.v[0];\n' if ubo else '    U a = U(uint64_t(r1) << 32 | uint64_t(r2));\n    c += a.v[0];\n'
    if tex:
        s += '    c += texture(sampler2D(tx, sm), gl_FragCoord.xy / 64.0);\n'
    if img:
        s += '    ivec2 p = ivec2(gl_FragCoord.xy);\n    imageStore(im, p, uvec4(imageLoad(im, p).x + uint(c.x), 0, 0, 0));\n'
    return s + '    o = c;\n}\n'


C = [('cpush', dict(ubo=0, bda=1)), ('cubo', dict(ubo=1, bda=1)), ('cubo16', dict(ubo=1, bda=1, local=16)),
     ('cfetch1', dict(tex=1)), ('ctex1', dict(tex=1, smp=1)), ('ctex2', dict(tex=2, smp=2)), ('ctex4', dict(tex=4, smp=1)),
     ('ctex1hi', dict(tex=1, smp=1, base=100)), ('ctexnoubo', dict(ubo=0, tex=1, smp=1)),
     ('cimg1', dict(img=1)), ('cimg2', dict(img=2)), ('cimgonly', dict(ubo=0, bda=0, img=1)), ('cimgbda', dict(ubo=0, img=1)),
     ('cheap01', dict(heap=(0, 1))), ('cheap0', dict(heap=(0,))), ('cheap2', dict(heap=(2,))), ('cheap3', dict(heap=(3,))),
     ('cheap4', dict(heap=(4,))), ('cmix', dict(tex=1, smp=1, img=1))]
G = [('fnone', dict()), ('fubo', dict(ubo=1)), ('fbda', dict(ubo=1, bda=1)), ('fpush', dict(bda=1)), ('ftex', dict(tex=1)),
     ('fimg', dict(img=1)), ('fimgbda', dict(ubo=1, bda=1, img=1))]

if __name__ == '__main__':
    here = os.path.dirname(os.path.abspath(__file__))
    with open(os.path.join(here, 'sweep.txt'), 'w') as f:
        for n, k in C:
            open(os.path.join(here, n + '.comp'), 'w').write(comp(**k))
            f.write(f'{n} compute {" ".join(f"{a}={v}" for a, v in k.items())}\n')
        open(os.path.join(here, 'gv.vert'), 'w').write(VS)
        for n, k in G:
            open(os.path.join(here, n + '.frag'), 'w').write(frag(**k))
            f.write(f'{n} graphics gv.vert + {n}.frag {" ".join(f"{a}={v}" for a, v in k.items())}\n')
