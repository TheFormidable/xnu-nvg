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

/* ---- motion instances (nvg_rt.h, nvg_as_convert.comp): the hardware's structure skips them (mask 0), and the shader traces
 * each one's structure in turn with the ray moved into it. This prepares instance i of the list for the ray. */
struct nvg_mi {
    u64 child;                        /* the structure to trace */
    u32 index, user, ift, flags, face; /* flags: the ray flags to trace it with; face: the instance flips front facing */
    float o[3], d[3];                 /* the ray in the instance's object space */
    float o2w[12], w2o[12];           /* object to world at the ray's time and its inverse: 4 columns of 3 */
};
/* the matrix of two component transforms at s between them: everything linear except the rotation, which turns at constant
 * speed the short way round (spherical interpolation, by halving the arc: each midpoint is exact) */
static void components(const G float *a, const G float *b, float s, float *m) {
    float p[16], q0[4], q1[4];
    for (u32 j = 0; j < 16; j++) p[j] = a[j] + (b[j] - a[j]) * s;
    float d = 0.0f;
    for (u32 j = 0; j < 4; j++) { q0[j] = a[9 + j]; q1[j] = b[9 + j]; d += q0[j] * q1[j]; }
    if (d < 0.0f) for (u32 j = 0; j < 4; j++) q1[j] = -q1[j];
    float f = s;
    for (u32 step = 0; step < 20 && f > 0.0f && f < 1.0f; step++) {
        float mid[4], l = 0.0f;
        for (u32 j = 0; j < 4; j++) { mid[j] = q0[j] + q1[j]; l += mid[j] * mid[j]; }
        const float inv = 1.0f / __builtin_sqrtf(l);
        for (u32 j = 0; j < 4; j++) mid[j] *= inv;
        f *= 2.0f;
        if (f >= 1.0f) { f -= 1.0f; for (u32 j = 0; j < 4; j++) q0[j] = mid[j]; }
        else for (u32 j = 0; j < 4; j++) q1[j] = mid[j];
    }
    const float *q = f >= 1.0f ? q1 : q0;
    float x = q[0], y = q[1], z = q[2], w = q[3];
    const float len = x * x + y * y + z * z + w * w, inv = len > 0.0f ? 1.0f / __builtin_sqrtf(len) : 0.0f;
    x *= inv; y *= inv; z *= inv; w *= inv;
    const float rot[9] = { 1.0f - 2.0f * (y * y + z * z), 2.0f * (x * y + z * w), 2.0f * (x * z - y * w),     /* by columns */
                           2.0f * (x * y - z * w), 1.0f - 2.0f * (x * x + z * z), 2.0f * (y * z + x * w),
                           2.0f * (x * z + y * w), 2.0f * (y * z - x * w), 1.0f - 2.0f * (x * x + y * y) };
    const float lin[9] = { p[0], 0.0f, 0.0f, p[3], p[1], 0.0f, p[4], p[5], p[2] };
    for (u32 r = 0; r < 3; r++) {
        for (u32 c = 0; c < 3; c++) m[c * 3 + r] = rot[r] * lin[c * 3] + rot[3 + r] * lin[c * 3 + 1] + rot[6 + r] * lin[c * 3 + 2];
        m[9 + r] = rot[r] * p[6] + rot[3 + r] * p[7] + rot[6 + r] * p[8] + p[13 + r];
    }
}
/* 0: past the end of the list; 1: this instance is skipped; 2: trace it */
u32 __nvg_minstance(u64 as, u32 i, u32 ray_mask, u32 ray_flags, float time, float ox, float oy, float oz, float dx, float dy,
                    float dz, struct nvg_mi *out) {
    const u64 list = *(const G u64 *)(as - 248u);
    if (!list) return 0;
    const G u32 *head = (const G u32 *)list;
    if (i >= head[0]) return 0;
    const G u32 *rec = (const G u32 *)(list + 16u + (u64)i * 48u);
    if (!(rec[4] & ray_mask & 0xffu)) return 1;
    const u32 options = rec[6], borders = rec[9], n = rec[8];   /* options: Metal's 1 no culling, 2 ccw, 4 opaque, 8 not */
    u32 flags = ray_flags;
    if (options & 1u) flags &= ~0x30u;
    else if (options & 2u) flags = (flags & ~0x30u) | ((flags & 0x10u) << 1) | ((flags & 0x20u) >> 1);
    if (!(flags & 3u)) {              /* the instance's opacity over the geometry's (the ray's is over both) */
        if (options & 4u) { if (flags & 0x40u) return 1; flags = (flags & ~0x80u) | 1u; }
        else if (options & 8u) { if (flags & 0x80u) return 1; flags = (flags & ~0x40u) | 2u; }
    }
    const float t0 = __builtin_bit_cast(float, rec[10]), t1 = __builtin_bit_cast(float, rec[11]);
    if (time < t0) { if (borders & 1u) return 1; time = t0; }
    if (time > t1) { if (borders & 2u) return 1; time = t1; }
    const float pos = t1 > t0 ? (time - t0) / (t1 - t0) * (float)(n - 1u) : 0.0f;
    u32 k = (u32)pos;
    if (k > n - 2u) k = n - 2u;
    const float s = pos - (float)k;
    const u64 first = list + head[1] + (u64)(rec[7] + k) * head[2];
    const G float *m0 = (const G float *)first, *m1 = (const G float *)(first + head[2]);
    const u32 rows = options >> 16 & 1u;
    float m[12];                      /* column major: column c's row r at c * 3 + r */
    if (options >> 17 & 1u) components(m0, m1, n > 1u ? s : 0.0f, m);
    else
        for (u32 c = 0; c < 4; c++)
            for (u32 r = 0; r < 3; r++) {
                const u32 at = rows ? r * 4u + c : c * 3u + r;
                m[c * 3u + r] = m0[at] + (m1[at] - m0[at]) * s;
            }
    const v3 a0 = { m[0], m[1], m[2] }, a1 = { m[3], m[4], m[5] }, a2 = { m[6], m[7], m[8] }, t = { m[9], m[10], m[11] };
    v3 r0 = cross(a1, a2), r1 = cross(a2, a0), r2 = cross(a0, a1);
    const float det = dot(a0, r0);
    if (det == 0.0f) return 1;        /* a flat instance: nothing to hit */
    const float inv = 1.0f / det;
    r0.x *= inv; r0.y *= inv; r0.z *= inv; r1.x *= inv; r1.y *= inv; r1.z *= inv; r2.x *= inv; r2.y *= inv; r2.z *= inv;
    const v3 o = { ox - t.x, oy - t.y, oz - t.z }, d = { dx, dy, dz };
    out->child = *(const G u64 *)rec; out->index = rec[2]; out->user = rec[3]; out->ift = rec[5];
    out->flags = flags; out->face = options >> 1 & 1u;
    out->o[0] = dot(r0, o); out->o[1] = dot(r1, o); out->o[2] = dot(r2, o);
    out->d[0] = dot(r0, d); out->d[1] = dot(r1, d); out->d[2] = dot(r2, d);
    for (u32 j = 0; j < 12; j++) out->o2w[j] = m[j];
    const float inverse[12] = { r0.x, r1.x, r2.x, r0.y, r1.y, r2.y, r0.z, r1.z, r2.z, -dot(r0, t), -dot(r1, t), -dot(r2, t) };
    for (u32 j = 0; j < 12; j++) out->w2o[j] = inverse[j];
    return 2;
}
