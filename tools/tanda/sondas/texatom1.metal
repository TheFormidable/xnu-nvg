// texatom1 (texture atomics, 22-dic): one thread, one op at a coordinate, on a 2D / 1D / buffer r32 uint texture;
// op 0 atomic_fetch_add(1), op 1 write(7) (control). The read kernels copy every texel to a buffer.
#include <metal_stdlib>
using namespace metal;
struct Op { uint2 c; uint op; uint pad; };
kernel void one2d(texture2d<uint, access::read_write> t [[texture(0)]], constant Op &o [[buffer(0)]], device uint *r [[buffer(1)]]) {
  if (o.op == 0) r[0] = t.atomic_fetch_add(o.c, 1u).x; else t.write(uint4(7), o.c);
}
kernel void one1d(texture1d<uint, access::read_write> t [[texture(0)]], constant Op &o [[buffer(0)]], device uint *r [[buffer(1)]]) {
  if (o.op == 0) r[0] = t.atomic_fetch_add(o.c.x, 1u).x; else t.write(uint4(7), o.c.x);
}
kernel void onebuf(texture_buffer<uint, access::read_write> t [[texture(0)]], constant Op &o [[buffer(0)]], device uint *r [[buffer(1)]]) {
  if (o.op == 0) r[0] = t.atomic_fetch_add(o.c.x, 1u).x; else t.write(uint4(7), o.c.x);
}
kernel void rd2d(texture2d<uint, access::read> t [[texture(0)]], device uint *v [[buffer(0)]], uint2 g [[thread_position_in_grid]]) {
  v[g.y * t.get_width() + g.x] = t.read(g).x;
}
kernel void rd1d(texture1d<uint, access::read> t [[texture(0)]], device uint *v [[buffer(0)]], uint g [[thread_position_in_grid]]) { v[g] = t.read(g).x; }
kernel void rdbuf(texture_buffer<uint, access::read> t [[texture(0)]], device uint *v [[buffer(0)]], uint g [[thread_position_in_grid]]) { v[g] = t.read(g).x; }
