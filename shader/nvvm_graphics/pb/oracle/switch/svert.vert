// SPDX-License-Identifier: GPL-3.0-only
// pb46 (layout_oracle switch): a switch over 11 cases, which NVIDIA's compiler makes a BRX jump table (NVuc sections 0x10
// and 4624, the table read from c[0x1]; QuartzCore's fixed_frag with fc_generic)
#version 450
layout(push_constant) uniform R { uint r0, r1, r2, r3, r4, r5, r6, r7, r8, r9, r10, r11; };
layout(location = 0) out vec4 col;
void main() {
    int op = gl_VertexIndex ^ int(r0);
    vec4 r = vec4(float(gl_VertexIndex));
    for (int i = 0; i < 4; i++) {
        switch ((op >> (i * 4)) & 15) {
        case 0: r = r * 1.5; break;      case 1: r = r.yzwx; break;        case 2: r = sqrt(abs(r)); break;
        case 3: r = r + 0.25; break;     case 4: r = exp2(r); break;       case 5: r = r.wzyx * r; break;
        case 6: r = sin(r); break;       case 7: r = 1.0 / (r + 2.0); break; case 8: r = fract(r * 3.0); break;
        case 9: r = r * r * r; break;    default: r = -r;
        }
    }
    col = r;
    gl_Position = vec4(float(gl_VertexIndex & 1), float(gl_VertexIndex >> 1), 0.0, 1.0);
}
