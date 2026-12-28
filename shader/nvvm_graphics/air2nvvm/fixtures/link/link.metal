// The icon shaders' shape (RenderBox custom_effect_fragment + IconRendering's clampToEdges_v1): an entry calling a
// [[visible]] function by another name (specializedName), which keeps a texture beside an array it fills in a loop.
#include <metal_stdlib>
using namespace metal;
struct Layer { texture2d<float> tex; float2 off[5]; };
[[visible]] float4 custom_fn(float2 p, texture2d<float> t, constant float *w);
#ifdef LINKED
[[visible]] float4 blur5(float2 p, texture2d<float> t, constant float *w) {
    constexpr sampler s(filter::linear);
    Layer l; l.tex = t;
    for (int i = 0; i < int(w[10]); ++i) l.off[i] = float2(w[i], w[i + 5]);
    return t.sample(s, p + l.off[0]) + t.sample(s, p + l.off[1]) + t.sample(s, p + l.off[2]) + t.sample(s, p + l.off[3]) + t.sample(s, p + l.off[4]);
}
#else
fragment float4 entry_fragment(float4 pos [[position]], constant float *w [[buffer(0)]], texture2d<float> t [[texture(0)]]) {
    return custom_fn(pos.xy, t, w);
}
#endif
