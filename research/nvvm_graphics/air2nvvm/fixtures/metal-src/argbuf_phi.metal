// air2nvvm fixture (own code): a texture and sampler read from an argument buffer in two blocks, merged by a phi.
// The same field (constant index) is loaded in each predecessor block and the sample after the merge takes the phi of
// both loads (texture and sampler), the shape that "sample not bound to a [[texture]]/[[sampler]]" refuses.
#include <metal_stdlib>
using namespace metal;
struct Mat { texture2d<float> t [[id(0)]]; sampler s [[id(1)]]; texture2d<float> u [[id(2)]]; };
struct K { float4 k; };
fragment float4 argbuf_phi(float4 p [[position]], constant Mat &m [[buffer(0)]], constant K &c [[buffer(1)]])
{
    float2 uv = p.xy * c.k.xy;
    float acc = 0;
    if (c.k.z > 0) {
        acc += m.t.sample(m.s, uv).x;
        acc += m.t.sample(m.s, uv + 0.2).x;
        uv *= c.k.w;
    } else {
        acc += m.u.sample(m.s, uv).z;
    }
    acc += m.t.sample(m.s, uv).y;
    return float4(acc, uv, float(m.t.get_width()));
}
