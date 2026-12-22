// texatomic (PB7, 8f6c0125): atomic_fetch_add on a texture2d<uint, read_write> reached through an argument buffer, many
// threads on few texels; each thread keeps the value it got back.
#include <metal_stdlib>
using namespace metal;
struct Args { texture2d<uint, access::read_write> t [[id(0)]]; };
kernel void texatomic(constant Args &a [[buffer(0)]], device uint *old [[buffer(1)]], uint g [[thread_position_in_grid]]) {
  uint2 c = uint2(g % 4, (g / 4) % 4);
  old[g] = a.t.atomic_fetch_add(c, 1u).x;
}
// the texels read back by the GPU (the check does not rely on getBytes of the texture)
kernel void texread(texture2d<uint, access::read> t [[texture(0)]], device uint *v [[buffer(0)]], uint g [[thread_position_in_grid]]) {
  v[g] = t.read(uint2(g % 4, g / 4)).x;
}
