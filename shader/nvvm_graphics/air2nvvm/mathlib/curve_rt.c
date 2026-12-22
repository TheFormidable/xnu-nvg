/* SPDX-License-Identifier: GPL-3.0-only
 * Ray / curve intersection linked into shaders that trace curve_data (M36): finds the candidate box's curve segment through
 * the structure's header (nvg_rt.h: NVG_AS_HEADER) and intersects it with the reference's curve_math.h. */
#include "../../../../metal/shader/curves/curve_float.h"

typedef unsigned long long u64;
typedef unsigned int u32;
#define G __attribute__((address_space(1)))
struct entry { u64 points, radii, indices; u32 point_stride, radius_stride, flags, segments; };

/* half to float in integer ops: NVIDIA's compiler gives no NVuc for llvm.convert.from.fp16 */
static inline float half_f(u32 h) {
    const u32 s = (h & 0x8000u) << 16, e = h >> 10 & 31u, m = h & 0x3ffu;
    const float sub = (float)m * 0x1p-24f;                        /* e == 0: zero or subnormal */
    const u32 bits = e == 31u ? s | 0x7f800000u | m << 13 : e ? s | (e + 112u) << 23 | m << 13 : s | __builtin_bit_cast(u32, sub);
    return __builtin_bit_cast(float, bits);
}
static inline float load_f(u64 a, int half) {
    return half ? half_f(*(const G unsigned short *)a) : *(const G float *)a;
}
/* 0: the box is not a curve's; 1: the curve is hit at *t (curve parameter *u) within [tmin, tmax]; 2: a curve, missed */
u32 __nvg_curve(u64 as, u32 flags, u32 instance, u32 geometry, u32 primitive, float ox, float oy, float oz, float dx, float dy,
                float dz, float tmin, float tmax, float *t, float *u) {
    const u64 header = *(const G u64 *)(as - 256u);
    if (!header) return 0;
    const u64 table = ((const G u64 *)header)[instance];
    if (!table) return 0;
    const G struct entry *e = (const G struct entry *)table + geometry;
    const u32 f = e->flags;
    if (!f) return 0;
    if (flags & 0x40u) return 2;            /* curves are opaque: CullOpaque skips them */
    if (primitive >= e->segments) return 2;
    const u32 n = f >> 2 & 7u, half_p = f >> 8 & 1u, half_r = f >> 9 & 1u, es = half_p ? 2u : 4u;
    const u32 first = f >> 10 & 1u ? ((const G u32 *)e->indices)[primitive] : ((const G unsigned short *)e->indices)[primitive];
    struct cv_curve c;
    for (u32 i = 0; i < 4; i++) {
        const u32 k = first + (i < n ? i : 0u);
        const u64 p = e->points + (u64)k * e->point_stride;
        c.p[i] = v3_(vf_(load_f(p, half_p)), vf_(load_f(p + es, half_p)), vf_(load_f(p + 2 * es, half_p)));
        c.r[i] = vf_(load_f(e->radii + (u64)k * e->radius_stride, half_r));
    }
    c.basis = vf_((float)(f & 3u)); c.count = vf_((float)n); c.flat = f >> 5 & 1u; c.caps = vf_((float)(f >> 6 & 3u));
    struct cv_ray r = { v3_(vf_(ox), vf_(oy), vf_(oz)), v3_(vf_(dx), vf_(dy), vf_(dz)), vf_(tmin), vf_(tmax) };
    const struct cv_hit h = cv_intersect(&cv_float_ops, &c, &r);
    if (!h.hit) return 2;
    *t = fv_(h.t); *u = fv_(h.u);
    return 1;
}
