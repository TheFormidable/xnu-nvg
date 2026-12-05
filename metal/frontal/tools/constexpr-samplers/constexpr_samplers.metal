// One function per constexpr sampler value, to read AIR's __air_sampler_state encoding off Apple's compiler:
//   xcrun -sdk macosx metal -c constexpr_samplers.metal -o cs.air && llvm-dis cs.air
// Measured on 25G342 (05-dic): the table in metal/core/nvg_sampler.c (nvg_sampler_desc_from_air) and the test
// "constexpr" of metal/core/test_textures.c. MSL has no compare_func::none: a sampler without one gets never (8).
#include <metal_stdlib>
using namespace metal;

kernel void k_a_zero(texture2d<float> t [[texture(0)]], device float4 *o [[buffer(0)]]) {
    constexpr sampler s(address::clamp_to_zero);
    o[0] = t.sample(s, float2(0.5));
}
kernel void k_a_edge(texture2d<float> t [[texture(0)]], device float4 *o [[buffer(0)]]) {
    constexpr sampler s(address::clamp_to_edge);
    o[0] = t.sample(s, float2(0.5));
}
kernel void k_a_repeat(texture2d<float> t [[texture(0)]], device float4 *o [[buffer(0)]]) {
    constexpr sampler s(address::repeat);
    o[0] = t.sample(s, float2(0.5));
}
kernel void k_a_mirror(texture2d<float> t [[texture(0)]], device float4 *o [[buffer(0)]]) {
    constexpr sampler s(address::mirrored_repeat);
    o[0] = t.sample(s, float2(0.5));
}
kernel void k_a_border(texture2d<float> t [[texture(0)]], device float4 *o [[buffer(0)]]) {
    constexpr sampler s(address::clamp_to_border);
    o[0] = t.sample(s, float2(0.5));
}
kernel void k_s_repeat(texture2d<float> t [[texture(0)]], device float4 *o [[buffer(0)]]) {
    constexpr sampler s(s_address::repeat);
    o[0] = t.sample(s, float2(0.5));
}
kernel void k_t_repeat(texture2d<float> t [[texture(0)]], device float4 *o [[buffer(0)]]) {
    constexpr sampler s(t_address::repeat);
    o[0] = t.sample(s, float2(0.5));
}
kernel void k_r_repeat(texture2d<float> t [[texture(0)]], device float4 *o [[buffer(0)]]) {
    constexpr sampler s(r_address::repeat);
    o[0] = t.sample(s, float2(0.5));
}
kernel void k_mag_lin(texture2d<float> t [[texture(0)]], device float4 *o [[buffer(0)]]) {
    constexpr sampler s(mag_filter::linear);
    o[0] = t.sample(s, float2(0.5));
}
kernel void k_min_lin(texture2d<float> t [[texture(0)]], device float4 *o [[buffer(0)]]) {
    constexpr sampler s(min_filter::linear);
    o[0] = t.sample(s, float2(0.5));
}
kernel void k_mip_near(texture2d<float> t [[texture(0)]], device float4 *o [[buffer(0)]]) {
    constexpr sampler s(mip_filter::nearest);
    o[0] = t.sample(s, float2(0.5));
}
kernel void k_mip_lin(texture2d<float> t [[texture(0)]], device float4 *o [[buffer(0)]]) {
    constexpr sampler s(mip_filter::linear);
    o[0] = t.sample(s, float2(0.5));
}
kernel void k_pixel(texture2d<float> t [[texture(0)]], device float4 *o [[buffer(0)]]) {
    constexpr sampler s(coord::pixel);
    o[0] = t.sample(s, float2(0.5));
}
kernel void k_aniso2(texture2d<float> t [[texture(0)]], device float4 *o [[buffer(0)]]) {
    constexpr sampler s(max_anisotropy(2));
    o[0] = t.sample(s, float2(0.5));
}
kernel void k_aniso16(texture2d<float> t [[texture(0)]], device float4 *o [[buffer(0)]]) {
    constexpr sampler s(max_anisotropy(16));
    o[0] = t.sample(s, float2(0.5));
}
kernel void k_lod(texture2d<float> t [[texture(0)]], device float4 *o [[buffer(0)]]) {
    constexpr sampler s(lod_clamp(1.5, 7.25));
    o[0] = t.sample(s, float2(0.5));
}
kernel void k_bc_tb(texture2d<float> t [[texture(0)]], device float4 *o [[buffer(0)]]) {
    constexpr sampler s(border_color::transparent_black, address::clamp_to_border);
    o[0] = t.sample(s, float2(0.5));
}
kernel void k_bc_ob(texture2d<float> t [[texture(0)]], device float4 *o [[buffer(0)]]) {
    constexpr sampler s(border_color::opaque_black, address::clamp_to_border);
    o[0] = t.sample(s, float2(0.5));
}
kernel void k_bc_ow(texture2d<float> t [[texture(0)]], device float4 *o [[buffer(0)]]) {
    constexpr sampler s(border_color::opaque_white, address::clamp_to_border);
    o[0] = t.sample(s, float2(0.5));
}
kernel void k_default(texture2d<float> t [[texture(0)]], device float4 *o [[buffer(0)]]) {
    constexpr sampler s(filter::nearest);
    o[0] = t.sample(s, float2(0.5));
}
kernel void c_less(depth2d<float> t [[texture(0)]], device float *o [[buffer(0)]]) {
    constexpr sampler s(compare_func::less);
    o[0] = t.sample_compare(s, float2(0.5), 0.5);
}
kernel void c_less_equal(depth2d<float> t [[texture(0)]], device float *o [[buffer(0)]]) {
    constexpr sampler s(compare_func::less_equal);
    o[0] = t.sample_compare(s, float2(0.5), 0.5);
}
kernel void c_greater(depth2d<float> t [[texture(0)]], device float *o [[buffer(0)]]) {
    constexpr sampler s(compare_func::greater);
    o[0] = t.sample_compare(s, float2(0.5), 0.5);
}
kernel void c_greater_equal(depth2d<float> t [[texture(0)]], device float *o [[buffer(0)]]) {
    constexpr sampler s(compare_func::greater_equal);
    o[0] = t.sample_compare(s, float2(0.5), 0.5);
}
kernel void c_equal(depth2d<float> t [[texture(0)]], device float *o [[buffer(0)]]) {
    constexpr sampler s(compare_func::equal);
    o[0] = t.sample_compare(s, float2(0.5), 0.5);
}
kernel void c_not_equal(depth2d<float> t [[texture(0)]], device float *o [[buffer(0)]]) {
    constexpr sampler s(compare_func::not_equal);
    o[0] = t.sample_compare(s, float2(0.5), 0.5);
}
kernel void c_always(depth2d<float> t [[texture(0)]], device float *o [[buffer(0)]]) {
    constexpr sampler s(compare_func::always);
    o[0] = t.sample_compare(s, float2(0.5), 0.5);
}
kernel void c_never(depth2d<float> t [[texture(0)]], device float *o [[buffer(0)]]) {
    constexpr sampler s(compare_func::never);
    o[0] = t.sample_compare(s, float2(0.5), 0.5);
}
