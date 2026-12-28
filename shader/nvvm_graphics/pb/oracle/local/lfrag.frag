// SPDX-License-Identifier: GPL-3.0-only
// pb45 (layout_oracle local): a dynamically indexed private array, which NVIDIA's compiler puts in local memory (NVuc section 0x15)
#version 450
layout(push_constant) uniform R { uint r0, r1, r2, r3, r4, r5, r6, r7, r8, r9, r10, r11; };
layout(location = 0) in vec4 col;
layout(location = 0) out vec4 o;
void main() {
    vec4 a[64];
    for (int i = 0; i < 64; i++) a[i] = col * float(i + int(r1));
    o = a[int(r0) & 63] + a[int(col.x * 63.0) & 63];
}
