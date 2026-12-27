// SPDX-License-Identifier: GPL-3.0-only
// pb45 (layout_oracle local): a dynamically indexed private array, which NVIDIA's compiler puts in local memory (NVuc section 0x15)
#version 450
layout(push_constant) uniform R { uint r0, r1, r2, r3, r4, r5, r6, r7, r8, r9, r10, r11; };
layout(location = 0) out vec4 col;
void main() {
    vec4 a[64];
    for (int i = 0; i < 64; i++) a[i] = vec4(float(gl_VertexIndex + i + int(r1)));
    col = a[int(r0) & 63] + a[gl_VertexIndex & 63];
    gl_Position = vec4(float(gl_VertexIndex & 1), float(gl_VertexIndex >> 1), 0.0, 1.0);
}
