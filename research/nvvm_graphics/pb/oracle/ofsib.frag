#version 450
// S6/rogbuf oracle (19-dic): ofst's read-modify-write of device memory inside a pixel-ordered interlock, as air2nvvm
// lowers device uint *b [[raster_order_group(0)]]: the S3 state of an interlocked fragment that stores to a buffer
#extension GL_ARB_fragment_shader_interlock : require
#extension GL_EXT_buffer_reference : require
#extension GL_EXT_shader_explicit_arithmetic_types_int64 : require
#extension GL_EXT_scalar_block_layout : require
layout(pixel_interlock_ordered) in;
layout(push_constant) uniform R { uint r0, r1, r2, r3, r4, r5, r6, r7, r8, r9, r10, r11; };
layout(set = 1, binding = 640, scalar) uniform T { uint64_t t[31]; };
layout(buffer_reference, scalar) buffer B { uint v[]; };
layout(location = 0) in vec4 col;
layout(location = 0) out vec4 o;
void main() {
    B b = B(t[0]);
    uint i = uint(gl_FragCoord.x) + 64u * uint(gl_FragCoord.y);
    beginInvocationInterlockARB();
    b.v[i] = b.v[i] + 1u + r6;
    endInvocationInterlockARB();
    o = col;
}
