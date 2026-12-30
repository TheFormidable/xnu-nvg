/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 TheFormidable
 * __nvg_curve: lee un segmento de la tabla de la estructura y lo corta con el rayo (docs/reescritura/curvas.md). Se
 * enlaza en los shaders con curve_data (lower_rt.cpp). */
#include "../../../../metal/shader/curves/curve_math.h"

typedef unsigned long long u64;
typedef unsigned int u32;
#ifdef __NVPTX__
#define G __attribute__((address_space(1))) /* memoria global */
#else
#define G /* la prueba de CPU */
#endif

struct entry { u64 points, radii, indices; u32 point_stride, radius_stride, flags, segments; }; /* nvg_as_curve_entry */
#define MOTION 0x80000000u
#define VANISH_START 0x40000000u
#define VANISH_END 0x20000000u
#define MOTION_CURVES 0x08000000u
#define HALF_POINTS 0x100u
#define HALF_RADII 0x200u
#define INDEX32 0x400u

static inline float half_value(u32 h)
{
    const u32 sign = (h & 0x8000u) << 16, e = h >> 10 & 31u, m = h & 0x3ffu;
    if (!e) return (sign ? -0x1p-24f : 0x1p-24f) * (float)m;
    const union { u32 bits; float f; } v = { sign | (e == 31u ? 0xffu : e + 112u) << 23 | m << 13 };
    return v.f;
}

static inline float element(u64 at, u32 half, u32 i)
{
    return half ? half_value(((const G unsigned short *)at)[i]) : ((const G float *)at)[i];
}

static inline u32 first_point(const G struct entry *e, u32 segment)
{
    return e->flags & INDEX32 ? ((const G u32 *)e->indices)[segment] : ((const G unsigned short *)e->indices)[segment];
}

/* punto de control i; en curvas con movimiento, entre los fotogramas key y key+1 */
static inline nvg_cp control(const G struct entry *e, u32 i, u64 key, u64 key_bytes, float s)
{
    const u32 hp = e->flags & HALF_POINTS, hr = e->flags & HALF_RADII;
    const u64 p = e->points + key * key_bytes + (u64)i * e->point_stride;
    const u64 r = e->radii + key * key_bytes + (u64)i * e->radius_stride;
    nvg_cp c = { { element(p, hp, 0), element(p, hp, 1), element(p, hp, 2) }, element(r, hr, 0) };
    if (s > 0.0f) {
        const nvg_cp d = { { element(p + key_bytes, hp, 0), element(p + key_bytes, hp, 1), element(p + key_bytes, hp, 2) },
                           element(r + key_bytes, hr, 0) };
        c = nvg_mix3(c, 1.0f - s, d, s, d, 0.0f);
    }
    return c;
}

u32 __nvg_curve(u64 as, u32 flags, u32 instance, u32 geometry, u32 primitive, float ox, float oy, float oz, float dx,
                float dy, float dz, float tmin, float tmax, float time, float *t, float *u)
{
    (void)flags; /* la opacidad ya la filtra el recorrido y las curvas no tienen cara trasera */
    const u64 header = *(const G u64 *)(as - 256u);
    if (!header) return 0;
    const u64 table = ((const G u64 *)header)[instance] & ~15ull;
    if (!table) return 0;
    const G struct entry *e = (const G struct entry *)table + geometry;
    const u32 f = e->flags;
    if (!f || (f & MOTION && !(f & MOTION_CURVES))) return 0;
    if (primitive >= e->segments) return 2;

    u64 key = 0, key_bytes = 0;
    float s = 0.0f;
    if (f & MOTION) {
        const G float *range = (const G float *)(e->points - 16u);
        const G u32 *info = (const G u32 *)(e->points - 8u);
        const float start = range[0], end = range[1];
        const u32 keys = info[0];
        key_bytes = info[1];
        if ((time < start && f & VANISH_START) || (time > end && f & VANISH_END)) return 2;
        float pos = end > start ? (time - start) / (end - start) * (float)(keys - 1u) : 0.0f;
        pos = __builtin_fminf(__builtin_fmaxf(pos, 0.0f), (float)(keys - 1u));
        u32 k = (u32)pos;
        if (k > keys - 2u) k = keys - 2u;
        key = k;
        s = pos - (float)k;
    }

    const u32 basis = f & 3u, count = f >> 2 & 7u, flat = f >> 5 & 1u, caps = f >> 6 & 3u;
    if (count < 2u || count > 4u) return 2;
    const u32 first = first_point(e, primitive), step = basis == NVG_BASIS_BEZIER ? count - 1u : 1u;
    u32 ends = 3u; /* extremo salvo que el segmento vecino continúe la curva */
    if (primitive && first_point(e, primitive - 1u) + step == first) ends &= ~1u;
    if (primitive + 1u < e->segments && first + step == first_point(e, primitive + 1u)) ends &= ~2u;

    nvg_cp c[4], q[4];
    for (u32 i = 0; i < count; i++) c[i] = control(e, first + i, key, key_bytes, s);
    nvg_to_bezier(basis, count, c, q);
    const nvg_v3 o = { ox, oy, oz }, d = { dx, dy, dz };
    return nvg_curve_hit(q, (int)flat, caps, ends, o, d, tmin, tmax, t, u) ? 1u : 2u;
}
