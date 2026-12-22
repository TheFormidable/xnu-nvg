// texatomic, direct binding: the same atomic_fetch_add on a [[texture(0)]] read_write texture (texatomic.m ... direct)
#include <metal_stdlib>
using namespace metal;
kernel void texatomic(texture2d<uint, access::read_write> t [[texture(0)]], device uint *old [[buffer(1)]], uint g [[thread_position_in_grid]]) {
  uint2 c = uint2(g % 4, (g / 4) % 4);
  old[g] = t.atomic_fetch_add(c, 1u).x;
}
// the texels read back by the GPU (the check does not rely on getBytes of the texture)
kernel void texread(texture2d<uint, access::read> t [[texture(0)]], device uint *v [[buffer(0)]], uint g [[thread_position_in_grid]]) {
  v[g] = t.read(uint2(g % 4, g / 4)).x;
}
