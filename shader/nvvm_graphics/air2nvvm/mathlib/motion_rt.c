/* SPDX-License-Identifier: GPL-3.0-only
 * Ray / moving triangle intersection, linked into shaders whose intersector<> has primitive_motion. Vulkan's ray queries
 * have no motion, so a motion triangle geometry is built as one box per triangle over all its keyframes (nvg_rt.c,
 * nvg_as_motion_boxes.comp) and intersected here at the ray's time, through the structure's header and geometry table
 * (nvg_rt.h). The entry has the curve entry's layout: data = keyframe 0's vertices (the time range in the 8 bytes 16
 * before them), key_bytes from a keyframe to the next, indices (0: none). */
typedef unsigned long long u64;
typedef unsigned int u32;
#define G __attribute__((address_space(1)))
struct entry { u64 data, key_bytes, indices; u32 stride, keys, flags, triangles; };
/* entry flags (nvg_rt.h NVG_AS_MOTION_*) */
#define MOTION 0x80000000u
#define VANISH_START 0x40000000u
#define VANISH_END 0x20000000u
#define BOXES 0x10000000u
#define CURVES 0x08000000u
#define TRANSFORM 0x04000000u
#define ROW_MAJOR 0x02000000u
#define OPAQUE 8u
#define HALF 0x100u
#define INDEX32 0x400u

typedef struct { float x, y, z; } v3;
static inline v3 sub(v3 a, v3 b) { v3 r = { a.x - b.x, a.y - b.y, a.z - b.z }; return r; }
static inline float dot(v3 a, v3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
static inline v3 cross(v3 a, v3 b) { v3 r = { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x }; return r; }
static inline float half_f(u32 h) {
    const u32 s = (h & 0x8000u) << 16, e = h >> 10 & 31u, m = h & 0x3ffu;
    const float tiny = (float)m * 0x1p-24f;
    const u32 bits = e == 31u ? s | 0x7f800000u | m << 13 : e ? s | (e + 112u) << 23 | m << 13 : s | __builtin_bit_cast(u32, tiny);
    return __builtin_bit_cast(float, bits);
}
static inline v3 vertex(u64 a, u32 half) {
    v3 p;
    if (half) {
        const G unsigned short *h = (const G unsigned short *)a;
        p.x = half_f(h[0]); p.y = half_f(h[1]); p.z = half_f(h[2]);
    } else {
        const G float *f = (const G float *)a;
        p.x = f[0]; p.y = f[1]; p.z = f[2];
    }
    return p;
}
/* 0: the box is not a moving triangle's (a moving bounding box in its time range too: the app's intersection function
 * takes it from there); 1: hit at *t with barycentrics *u, *v and Vulkan's facing *front, within (tmin, tmax); 3: the
 * same hit of a non-opaque triangle (an intersection function table decides);
 * 2: a moving triangle, missed or culled, or a moving box that has vanished */
u32 __nvg_motion(u64 as, u32 flags, u32 instance, u32 geometry, u32 primitive, float ox, float oy, float oz, float dx,
                 float dy, float dz, float time, float tmin, float tmax, float *t, float *u, float *v, u32 *front) {
    const u64 header = *(const G u64 *)(as - 256u);
    if (!header) return 0;
    const u64 slot = ((const G u64 *)header)[instance], table = slot & ~15ull;
    if (!table) return 0;
    const u32 options = (u32)slot & 15u;   /* nvg_as_convert.comp: 1 counterclockwise, 2 no culling, 4 opaque, 8 not */
    const G struct entry *e = (const G struct entry *)table + geometry;
    const u32 f = e->flags;
    if (!(f & MOTION) || f & CURVES) return 0;
    const float start = ((const G float *)(e->data - 16u))[0], end = ((const G float *)(e->data - 16u))[1];
    if (f & BOXES) return (time < start && f & VANISH_START) || (time > end && f & VANISH_END) ? 2 : 0;
    u32 opaque = (f & OPAQUE) != 0u;                      /* the geometry, the instance over it, the ray over both */
    if (options & 4u) opaque = 1;
    if (options & 8u) opaque = 0;
    if (flags & 0x1u) opaque = 1;
    if (flags & 0x2u) opaque = 0;
    if (flags & (opaque ? 0x40u : 0x80u)) return 2;       /* CullOpaque, CullNoOpaque */
    if (flags & 0x100u) return 2;                          /* SkipTriangles */
    if (primitive >= e->triangles) return 2;
    if (time < start) { if (f & VANISH_START) return 2; time = start; }
    if (time > end) { if (f & VANISH_END) return 2; time = end; }
    const float pos = end > start ? (time - start) / (end - start) * (float)(e->keys - 1u) : 0.0f;
    u32 k = (u32)pos;
    if (k > e->keys - 2u) k = e->keys - 2u;
    const float s = pos - (float)k;
    u32 at[3];
    for (u32 i = 0; i < 3; i++) {
        const u64 j = (u64)primitive * 3u + i;
        at[i] = !e->indices ? (u32)j : f & INDEX32 ? ((const G u32 *)e->indices)[j] : ((const G unsigned short *)e->indices)[j];
    }
    v3 p[3];
    for (u32 i = 0; i < 3; i++) {
        const u64 a = e->data + (u64)k * e->key_bytes + (u64)at[i] * e->stride;
        const v3 p0 = vertex(a, f & HALF), p1 = vertex(a + e->key_bytes, f & HALF);
        p[i].x = p0.x + (p1.x - p0.x) * s; p[i].y = p0.y + (p1.y - p0.y) * s; p[i].z = p0.z + (p1.z - p0.z) * s;
    }
    if (f & TRANSFORM) {   /* the geometry's matrix, before the keyframes' header */
        const G float *m = (const G float *)(e->data - 64u);
        const u32 row = f & ROW_MAJOR ? 4u : 1u, col = f & ROW_MAJOR ? 1u : 3u;
        for (u32 i = 0; i < 3; i++) {
            const v3 a = p[i];
            p[i].x = m[0] * a.x + m[col] * a.y + m[2 * col] * a.z + m[3 * col];
            p[i].y = m[row] * a.x + m[row + col] * a.y + m[row + 2 * col] * a.z + m[row + 3 * col];
            p[i].z = m[2 * row] * a.x + m[2 * row + col] * a.y + m[2 * row + 2 * col] * a.z + m[2 * row + 3 * col];
        }
    }
    const v3 o = { ox, oy, oz }, d = { dx, dy, dz };
    const v3 e1 = sub(p[1], p[0]), e2 = sub(p[2], p[0]), pv = cross(d, e2);
    const float det = dot(e1, pv);
    if (det == 0.0f) return 2;
    const float inv = 1.0f / det;
    const v3 tv = sub(o, p[0]), q = cross(tv, e1);
    const float bu = dot(tv, pv) * inv, bv = dot(d, q) * inv, bt = dot(e2, q) * inv;
    if (!(bu >= 0.0f && bv >= 0.0f && bu + bv <= 1.0f && bt > tmin && bt < tmax)) return 2;
    const u32 ff = (det < 0.0f) ^ (options & 1u);
    if (!(options & 2u) && flags & (ff ? 0x20u : 0x10u)) return 2;   /* CullFrontFacing, CullBackFacing */
    *t = bt; *u = bu; *v = bv; *front = ff;
    return opaque ? 1 : 3;
}
