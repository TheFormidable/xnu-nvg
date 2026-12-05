// NVGMetal textures probe kernels (nvgmetal_textures.m): sampling with a sampler, read and write access, arrays, 3D,
// a texture over a buffer, and a heap's texture: every texel checked on the CPU.
#include <metal_stdlib>
using namespace metal;

// nearest sampling at texel centres, written swizzled (bgra) to a write-only texture
kernel void tex_sample(texture2d<float> src [[texture(0)]], sampler s [[sampler(0)]],
                       texture2d<float, access::write> dst [[texture(1)]], uint2 gid [[thread_position_in_grid]])
{
    if (gid.x >= dst.get_width() || gid.y >= dst.get_height()) return;
    float2 uv = (float2(gid) + 0.5) / float2(src.get_width(), src.get_height());
    dst.write(src.sample(s, uv).bgra, gid);
}

// read() of an integer texture into a buffer
kernel void tex_read_u32(texture2d<uint> src [[texture(0)]], device uint *out [[buffer(0)]], uint2 gid [[thread_position_in_grid]])
{
    uint w = src.get_width();
    if (gid.x >= w || gid.y >= src.get_height()) return;
    out[gid.y * w + gid.x] = src.read(gid).r;
}

// one slice of a 2D array and one level (lod) of it, as uint (R32Uint)
kernel void tex_read_array(texture2d_array<uint> src [[texture(0)]], device uint *out [[buffer(0)]],
                           constant uint2 &slice_level [[buffer(1)]], uint2 gid [[thread_position_in_grid]])
{
    uint w = src.get_width(slice_level.y), h = src.get_height(slice_level.y);
    if (gid.x >= w || gid.y >= h) return;
    out[gid.y * w + gid.x] = src.read(gid, slice_level.x, slice_level.y).r;
}

// a 3D texture, every texel
kernel void tex_read_3d(texture3d<uint> src [[texture(0)]], device uint *out [[buffer(0)]], uint3 gid [[thread_position_in_grid]])
{
    uint w = src.get_width(), h = src.get_height(), d = src.get_depth();
    if (gid.x >= w || gid.y >= h || gid.z >= d) return;
    out[(gid.z * h + gid.y) * w + gid.x] = src.read(gid).r;
}

// read_write access (MTLReadWriteTextureTier1 formats: R32Uint): x -> x * 3 + 1
kernel void tex_rw(texture2d<uint, access::read_write> t [[texture(0)]], uint2 gid [[thread_position_in_grid]])
{
    if (gid.x >= t.get_width() || gid.y >= t.get_height()) return;
    uint v = t.read(gid).r;
    t.write(uint4(v * 3u + 1u), gid);
}

// a write-only integer texture and a buffer written by the same thread: when the buffer has the values and the texture
// not, the kernel ran and only the image store was lost
kernel void tex_store(texture2d<uint, access::write> t [[texture(0)]], device uint *out [[buffer(0)]], uint2 gid [[thread_position_in_grid]])
{
    if (gid.x >= t.get_width() || gid.y >= t.get_height()) return;
    uint v = gid.y * 16u + gid.x + 0x5000u;
    t.write(uint4(v), gid);
    out[gid.y * t.get_width() + gid.x] = v;
}

// tex_store without the size guard (dispatched with exactly the texture's size): when this one writes and tex_store
// does not, the size query of a storage texture is what fails
kernel void tex_store_ng(texture2d<uint, access::write> t [[texture(0)]], device uint *out [[buffer(0)]], uint2 gid [[thread_position_in_grid]])
{
    uint v = gid.y * 16u + gid.x + 0x6000u;
    t.write(uint4(v), gid);
    out[gid.y * 16u + gid.x] = v;
}

// the size queries themselves: a write-only, a read_write and a sampled texture
kernel void tex_size(texture2d<uint, access::write> w [[texture(0)]], texture2d<uint, access::read_write> rw [[texture(1)]],
                     texture2d<uint> r [[texture(2)]], device uint *out [[buffer(0)]])
{
    out[0] = w.get_width(); out[1] = w.get_height();
    out[2] = rw.get_width(); out[3] = rw.get_height();
    out[4] = r.get_width(); out[5] = r.get_height();
}

// sample-ng: tex_sample split in two without any size query (dispatched with exactly 16x16). tex_sample_buf samples
// through the application's sampler into a buffer (no image store); tex_fstore_ng stores floats into a write-only
// RGBA8Unorm texture (no sampler). Whichever fails names the broken half.
kernel void tex_sample_buf(texture2d<float> src [[texture(0)]], sampler s [[sampler(0)]], device uint *out [[buffer(0)]],
                           uint2 gid [[thread_position_in_grid]])
{
    float4 c = src.sample(s, (float2(gid) + 0.5) / 16.0);
    uint4 u = uint4(round(clamp(c, 0.0, 1.0) * 255.0));
    out[gid.y * 16u + gid.x] = u.x | u.y << 8 | u.z << 16 | u.w << 24;
}
kernel void tex_fstore_ng(texture2d<float, access::write> dst [[texture(0)]], uint2 gid [[thread_position_in_grid]])
{
    uint v = gid.x | gid.y << 8 | 0x22u << 24 | 0x80000000u;
    dst.write(float4(float(v & 0xffu), float((v >> 8) & 0xffu), float((v >> 16) & 0xffu), float(v >> 24)) / 255.0, gid);
}

// rw-ng: tex_rw without the size guard; the value read also goes to a buffer, so a lost read and a lost store differ
kernel void tex_rw_ng(texture2d<uint, access::read_write> t [[texture(0)]], device uint *out [[buffer(0)]],
                      uint2 gid [[thread_position_in_grid]])
{
    uint v = t.read(gid).r;
    out[gid.y * 16u + gid.x] = v;
    t.write(uint4(v * 3u + 1u), gid);
}

// rw-buf, fstore-buf: tex_rw (with its size guard) and tex_fstore_ng, each also writing a buffer. A kernel with no
// buffer does not read the address table and gets another S3 state; when these pass and tex_rw / tex_fstore_ng fail,
// the state of the kernels without a table is what is wrong, not the image store
kernel void tex_rw_buf(texture2d<uint, access::read_write> t [[texture(0)]], device uint *out [[buffer(0)]],
                       uint2 gid [[thread_position_in_grid]])
{
    if (gid.x >= t.get_width() || gid.y >= t.get_height()) return;
    uint v = t.read(gid).r;
    out[gid.y * 16u + gid.x] = v;
    t.write(uint4(v * 3u + 1u), gid);
}
kernel void tex_fstore_ng_buf(texture2d<float, access::write> dst [[texture(0)]], device uint *out [[buffer(0)]],
                              uint2 gid [[thread_position_in_grid]])
{
    uint v = gid.x | gid.y << 8 | 0x33u << 24 | 0x80000000u;
    dst.write(float4(float(v & 0xffu), float((v >> 8) & 0xffu), float((v >> 16) & 0xffu), float(v >> 24)) / 255.0, gid);
    out[gid.y * 16u + gid.x] = v;
}

// ws-smp: one sample per thread at (x, y) and explicit level z, packed to RGBA8 in a buffer (the sampler states and
// views CoreAnimation uses: nearest/linear, clamp to edge, mip filters, an sRGB view)
kernel void tex_sample_pts(texture2d<float> src [[texture(0)]], sampler s [[sampler(0)]], device const float4 *pts [[buffer(0)]],
                           device uint *out [[buffer(1)]], uint i [[thread_position_in_grid]])
{
    float4 p = pts[i];
    float4 c = src.sample(s, p.xy, level(p.z));
    uint4 u = uint4(round(clamp(c, 0.0, 1.0) * 255.0));
    out[i] = u.x | u.y << 8 | u.z << 16 | u.w << 24;
}

// nil: is_null_texture of a bound [[texture]]. NVGMetal writes heap entry 0's placeholder (a 1x1 zero RGBA8 view) into
// every binding nothing is bound to, and air2nvvm compares the binding's handle with heap entry 0's (PR #143): out[0]
// is texture(0)'s answer, out[1] texture(1)'s, out[2] the bits of texture(0)'s sample summed (0 for the placeholder)
kernel void tex_nil(texture2d<float> a [[texture(0)]], texture2d<float> b [[texture(1)]], sampler s [[sampler(0)]],
                    device uint *out [[buffer(0)]], uint gid [[thread_position_in_grid]])
{
    if (gid != 0u) return;
    out[0] = is_null_texture(a) ? 1u : 0u;
    out[1] = is_null_texture(b) ? 1u : 0u;
    float4 c = a.sample(s, float2(0.5));
    out[2] = as_type<uint>(c.x + c.y + c.z + c.w);
}
