// air2nvvm fixtures (own code), the two shapes left after the phi fix (9664e9f6):
// argbuf_phi_query: a texture from an argument buffer loaded in two blocks and merged by a phi whose only users are
//   size queries (get_width / get_height): no sample names the texture's type.
// argbuf_byval: a local copy of the argument-buffer struct built field by field (l.t = m.t) and passed by value to a
//   function that is not inlined: xcrun metal -O2 loads each handle as an i64 and makes it a pointer with inttoptr,
//   then wraps it in an insertvalue for the call ("sample not bound" after inlining). No Man's Sky's own shape is
//   close but not equal: there the handles are loaded as pointers and also stored into the local copy (an alloca
//   SROA cannot split because of a dynamic index into its float4 arrays), so the loads keep a store as a user
//   ("used other than to sample").
#include <metal_stdlib>
using namespace metal;
struct Mat { float4 v[8]; texture2d<float> t [[id(8)]]; sampler s [[id(9)]]; texture2d<float> u [[id(10)]]; };
struct K { float4 k; uint i; };

fragment float4 argbuf_phi_query(float4 p [[position]], constant Mat &m [[buffer(0)]], constant K &c [[buffer(1)]])
{
    float w;
    if (c.k.z > 0) w = float(m.t.get_width()) * c.k.x;
    else w = float(m.u.get_height());
    return float4(w, float(m.t.get_height()), p.xy);
}

__attribute__((noinline)) static float4 shade(Mat m, float2 uv, uint i)
{
    return m.t.sample(m.s, uv) * m.v[i & 7] + m.u.sample(m.s, uv * 2);
}
fragment float4 argbuf_byval(float4 p [[position]], constant Mat &m [[buffer(0)]], constant K &c [[buffer(1)]])
{
    Mat l;                   // a local copy built field by field (handles too): it cannot stay a pointer into the buffer
    for (int j = 0; j < 8; j++) l.v[j] = m.v[j] * c.k.w;
    l.t = m.t; l.s = m.s; l.u = m.u;
    return shade(l, p.xy * c.k.xy, c.i + 1);
}
