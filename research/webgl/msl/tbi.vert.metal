#include <metal_stdlib>
using namespace metal;
// [[base_instance]] as ANGLE reads it on instanced WebGL vertices (gl_InstanceID = instance_id - base_instance)
struct VOut { float4 pos [[position]]; float v [[user(locn0)]]; };
vertex VOut main0(uint vid [[vertex_id]], uint iid [[instance_id]], uint bi [[base_instance]])
{
    VOut o;
    o.pos = float4(float(vid & 1u), float(vid >> 1u), 0.0, 1.0);
    o.v = float(iid - bi);
    return o;
}
