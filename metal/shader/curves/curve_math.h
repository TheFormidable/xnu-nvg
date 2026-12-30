/* Intersección de rayos con curvas de radio variable (docs/reescritura/curvas.md). C puro, sin biblioteca.
 * SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 TheFormidable */
#ifndef NVG_CURVE_MATH_H
#define NVG_CURVE_MATH_H

#define NVG_CURVE_PIECES 32 /* tramos rectos como máximo por segmento */

typedef struct { float x, y, z; } nvg_v3;
typedef struct { nvg_v3 p; float r; } nvg_cp; /* punto de control con su radio */

enum { NVG_BASIS_BSPLINE, NVG_BASIS_CATMULL_ROM, NVG_BASIS_LINEAR, NVG_BASIS_BEZIER };
enum { NVG_CAPS_NONE, NVG_CAPS_DISK, NVG_CAPS_SPHERE };

static inline nvg_v3 nvg_add(nvg_v3 a, nvg_v3 b) { nvg_v3 c = { a.x + b.x, a.y + b.y, a.z + b.z }; return c; }
static inline nvg_v3 nvg_sub(nvg_v3 a, nvg_v3 b) { nvg_v3 c = { a.x - b.x, a.y - b.y, a.z - b.z }; return c; }
static inline nvg_v3 nvg_scale(nvg_v3 a, float s) { nvg_v3 c = { a.x * s, a.y * s, a.z * s }; return c; }
static inline float nvg_dot(nvg_v3 a, nvg_v3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

/* a·wa + b·wb + c·wc, punto y radio */
static inline nvg_cp nvg_mix3(nvg_cp a, float wa, nvg_cp b, float wb, nvg_cp c, float wc)
{
    nvg_cp o = { nvg_add(nvg_add(nvg_scale(a.p, wa), nvg_scale(b.p, wb)), nvg_scale(c.p, wc)), a.r * wa + b.r * wb + c.r * wc };
    return o;
}

/* El segmento en cualquier base, como Bézier cúbica q. Así el resto solo conoce una forma. */
static inline void nvg_to_bezier(unsigned basis, unsigned n, const nvg_cp *c, nvg_cp *q)
{
    const float t = 1.0f / 3.0f, s = 1.0f / 6.0f;
    if (basis == NVG_BASIS_LINEAR) {
        q[0] = c[0]; q[3] = c[1];
        q[1] = nvg_mix3(c[0], 2.0f * t, c[1], t, c[1], 0.0f);
        q[2] = nvg_mix3(c[0], t, c[1], 2.0f * t, c[1], 0.0f);
    } else if (basis == NVG_BASIS_CATMULL_ROM) {
        q[0] = c[1]; q[3] = c[2];
        q[1] = nvg_mix3(c[1], 1.0f, c[2], s, c[0], -s);
        q[2] = nvg_mix3(c[2], 1.0f, c[1], s, c[3], -s);
    } else if (n == 4) {
        if (basis == NVG_BASIS_BEZIER) { q[0] = c[0]; q[1] = c[1]; q[2] = c[2]; q[3] = c[3]; return; }
        q[0] = nvg_mix3(c[0], s, c[1], 4.0f * s, c[2], s);
        q[1] = nvg_mix3(c[1], 2.0f * t, c[2], t, c[2], 0.0f);
        q[2] = nvg_mix3(c[1], t, c[2], 2.0f * t, c[2], 0.0f);
        q[3] = nvg_mix3(c[1], s, c[2], 4.0f * s, c[3], s);
    } else { /* cuadrática: primero a Bézier cuadrática, luego se eleva */
        nvg_cp a = c[0], b = c[2];
        if (basis == NVG_BASIS_BSPLINE) { a = nvg_mix3(c[0], 0.5f, c[1], 0.5f, c[1], 0.0f); b = nvg_mix3(c[1], 0.5f, c[2], 0.5f, c[2], 0.0f); }
        q[0] = a; q[3] = b;
        q[1] = nvg_mix3(a, t, c[1], 2.0f * t, a, 0.0f);
        q[2] = nvg_mix3(b, t, c[1], 2.0f * t, b, 0.0f);
    }
}

static inline nvg_cp nvg_bezier(const nvg_cp *q, float x)
{
    const float y = 1.0f - x;
    nvg_cp a = nvg_mix3(q[0], y * y * y, q[1], 3.0f * y * y * x, q[2], 3.0f * y * x * x);
    nvg_cp o = nvg_mix3(a, 1.0f, q[3], x * x * x, q[3], 0.0f);
    if (o.r < 0.0f) o.r = 0.0f;
    return o;
}

/* Tramos para que la cuerda se aparte de la curva menos de 1/50 del radio: error <= 0,75·L/n². */
static inline int nvg_pieces(const nvg_cp *q)
{
    const nvg_v3 a = nvg_add(nvg_sub(q[0].p, nvg_scale(q[1].p, 2.0f)), q[2].p);
    const nvg_v3 b = nvg_add(nvg_sub(q[1].p, nvg_scale(q[2].p, 2.0f)), q[3].p);
    const float l = __builtin_sqrtf(__builtin_fmaxf(nvg_dot(a, a), nvg_dot(b, b)));
    const float r = (q[0].r + q[1].r + q[2].r + q[3].r) * 0.25f;
    if (l <= 0.0f) return 1;
    const float n = __builtin_sqrtf(37.5f * l / __builtin_fmaxf(r, l * 1e-3f));
    return n >= (float)NVG_CURVE_PIECES ? NVG_CURVE_PIECES : (int)n + 1;
}

/* dirección de la curva en un extremo (0 o 1), aunque haya puntos de control repetidos */
static inline nvg_v3 nvg_tangent(const nvg_cp *q, int end)
{
    for (int i = 1; i < 4; i++) {
        const nvg_v3 d = end ? nvg_sub(q[3].p, q[3 - i].p) : nvg_sub(q[i].p, q[0].p);
        if (nvg_dot(d, d) > 0.0f) return d;
    }
    const nvg_v3 z = { 0.0f, 0.0f, 0.0f };
    return z;
}

/* Lo mejor encontrado: distancia a lo largo del rayo (dirección unitaria) y parámetro. */
typedef struct { float lo, hi, u; int hit; } nvg_best;
/* Un extremo cortado por su plano: fuera de él (lado `out`) no hay superficie. */
typedef struct { nvg_v3 at, out; int on; } nvg_cut;

static inline void nvg_offer(nvg_best *h, const nvg_cut *cut, nvg_v3 o, nvg_v3 d, float t, float u)
{
    if (!(t > h->lo && t < h->hi)) return;
    const nvg_v3 x = nvg_add(o, nvg_scale(d, t));
    for (int i = 0; i < 2; i++)
        if (cut[i].on && nvg_dot(nvg_sub(x, cut[i].at), cut[i].out) > 0.0f) return;
    h->hi = t; h->u = u; h->hit = 1;
}

#define NVG_MISS 1e38f

/* entrada del rayo en una esfera, o NVG_MISS */
static inline float nvg_ball(nvg_v3 o, nvg_v3 d, nvg_cp c)
{
    const nvg_v3 m = nvg_sub(o, c.p);
    const float b = nvg_dot(m, d);
    const nvg_v3 p = nvg_sub(m, nvg_scale(d, b)); /* así no se restan dos cuadrados grandes */
    const float k = c.r * c.r - nvg_dot(p, p);
    return k >= 0.0f ? -b - __builtin_sqrtf(k) : NVG_MISS;
}

/*
 * Un tramo: la envolvente convexa de dos esferas. Al ser convexa tiene una sola entrada, la menor entre las de cada
 * esfera y la del cono tangente a ambas (rho·c + z·k = ra, con k = (ra - rb)/largo y c = sqrt(1 - k²)). Los cortes y
 * los límites se aplican a esa entrada, no a cada parte.
 */
static inline void nvg_cone(nvg_best *h, const nvg_cut *cut, nvg_v3 o, nvg_v3 d, nvg_cp a, nvg_cp b, float u0, float du)
{
    float best = nvg_ball(o, d, a), u = u0;
    const float tb = nvg_ball(o, d, b);
    if (tb < best) { best = tb; u = u0 + du; }
    const nvg_v3 ab = nvg_sub(b.p, a.p);
    const float len = __builtin_sqrtf(nvg_dot(ab, ab)), dr = a.r - b.r;
    if (len > __builtin_fabsf(dr)) { /* si no, una esfera contiene a la otra */
        const nvg_v3 w = nvg_scale(ab, 1.0f / len);
        const float k = dr / len, c2 = 1.0f - k * k, c = __builtin_sqrtf(c2);
        const nvg_v3 m = nvg_sub(o, a.p);
        const float z0 = nvg_dot(m, w), zd = nvg_dot(d, w);
        const nvg_v3 p = nvg_sub(m, nvg_scale(w, z0)), v = nvg_sub(d, nvg_scale(w, zd));
        const float e = a.r - k * z0, A = c2 * nvg_dot(v, v) - k * k * zd * zd, B = c2 * nvg_dot(p, v) + e * k * zd;
        const float C = c2 * nvg_dot(p, p) - e * e, D = B * B - A * C;
        if (D >= 0.0f) {
            const float root = __builtin_sqrtf(D), s2 = -(B + (B < 0.0f ? -root : root));
            const float ts[2] = { A != 0.0f ? s2 / A : NVG_MISS, s2 != 0.0f ? C / s2 : NVG_MISS };
            for (int i = 0; i < 2; i++) {
                const float t = ts[i], z = z0 + zd * t;
                if (!(t < best) || e - k * zd * t < 0.0f || z < a.r * k || z > len + b.r * k) continue;
                const nvg_v3 rad = nvg_add(p, nvg_scale(v, t));
                const float rho = __builtin_sqrtf(nvg_dot(rad, rad));
                /* solo entradas: la normal (radial·c, axial k) mira contra el rayo */
                if (nvg_dot(rad, v) * c + k * zd * rho > 0.0f) continue;
                const float s = (z - rho * k / c) / len;
                best = t;
                u = u0 + du * (s < 0.0f ? 0.0f : s > 1.0f ? 1.0f : s);
            }
        }
    }
    if (best < NVG_MISS) nvg_offer(h, cut, o, d, best, u);
}

/* disco que cierra un extremo cortado; solo desde fuera */
static inline void nvg_disk(nvg_best *h, nvg_v3 o, nvg_v3 d, const nvg_cut *cut, float r, float u)
{
    const float den = nvg_dot(d, cut->out);
    if (!(den < 0.0f)) return;
    const float t = nvg_dot(nvg_sub(cut->at, o), cut->out) / den;
    const nvg_v3 x = nvg_sub(nvg_add(o, nvg_scale(d, t)), cut->at);
    if (t > h->lo && t < h->hi && nvg_dot(x, x) <= r * r) { h->hi = t; h->u = u; h->hit = 1; }
}

/*
 * Cinta: en cada tramo, el punto más cercano al rayo, visto a lo largo de él. Tramos seguidos que aciertan son la misma
 * pasada de la cinta: de ellos vale el más centrado, y entre pasadas distintas, la primera.
 */
typedef struct { float miss, t, u; } nvg_pass; /* miss: (distancia/radio)², 2 si no hay pasada abierta */

static inline void nvg_close(nvg_best *h, nvg_pass *p)
{
    if (p->miss <= 1.0f && p->t > h->lo && p->t < h->hi) { h->hi = p->t; h->u = p->u; h->hit = 1; }
    p->miss = 2.0f;
}

static inline void nvg_ribbon(nvg_best *h, nvg_pass *pass, nvg_v3 o, nvg_v3 d, nvg_cp a, nvg_cp b, float u0, float du,
                              int open0, int open1)
{
    const nvg_v3 m = nvg_sub(a.p, o), ab = nvg_sub(b.p, a.p);
    const float z = nvg_dot(m, d), dz = nvg_dot(ab, d);
    const nvg_v3 p = nvg_sub(m, nvg_scale(d, z)), e = nvg_sub(ab, nvg_scale(d, dz));
    const float ee = nvg_dot(e, e);
    float s = ee > 0.0f ? -nvg_dot(p, e) / ee : 0.0f;
    const int out = (open0 && s < 0.0f) || (open1 && s > 1.0f);
    s = s < 0.0f ? 0.0f : s > 1.0f ? 1.0f : s;
    const nvg_v3 x = nvg_add(p, nvg_scale(e, s));
    const float r = a.r + (b.r - a.r) * s, xx = nvg_dot(x, x);
    if (out || !(xx <= r * r) || r <= 0.0f) { nvg_close(h, pass); return; }
    if (xx / (r * r) < pass->miss) { pass->miss = xx / (r * r); pass->t = z + dz * s; pass->u = u0 + s * du; }
}

/*
 * Un segmento entero. ends: bit 0 si q[0] es un extremo de la curva, bit 1 si lo es q[3].
 * 1 y escribe *t (en unidades de dir) y *u si el rayo entra en (tmin, tmax); 0 si no.
 */
static inline int nvg_curve_hit(const nvg_cp *q, int flat, unsigned caps, unsigned ends, nvg_v3 org, nvg_v3 dir,
                                float tmin, float tmax, float *t, float *u)
{
    const float len = __builtin_sqrtf(nvg_dot(dir, dir));
    if (!(len > 0.0f)) return 0;
    const nvg_v3 d = nvg_scale(dir, 1.0f / len);
    /* el origen se acerca a la curva para no perder precisión */
    const float shift = nvg_dot(nvg_sub(q[0].p, org), d);
    const nvg_v3 o = nvg_add(org, nvg_scale(d, shift));
    nvg_best h = { tmin * len - shift, tmax * len - shift, 0.0f, 0 };
    const int n = nvg_pieces(q);
    nvg_cut cut[2];
    for (int i = 0; i < 2; i++) {
        cut[i].at = q[i * 3].p;
        cut[i].out = nvg_tangent(q, i);
        if (!i) cut[i].out = nvg_scale(cut[i].out, -1.0f);
        cut[i].on = (ends >> i & 1u) && caps != NVG_CAPS_SPHERE;
    }
    nvg_cp a = nvg_bezier(q, 0.0f);
    nvg_pass pass = { 2.0f, 0.0f, 0.0f };
    for (int i = 0; i < n; i++) {
        const nvg_cp b = nvg_bezier(q, (float)(i + 1) / (float)n);
        const float u0 = (float)i / (float)n, du = 1.0f / (float)n;
        if (flat) {
            /* sin remate de esfera la cinta acaba recta (un disco de frente al rayo no tiene área) */
            nvg_ribbon(&h, &pass, o, d, a, b, u0, du, i == 0 && cut[0].on, i == n - 1 && cut[1].on);
        } else {
            /* cada plano solo recorta su tramo: una curva que vuelve sobre sí misma no pierde el resto */
            nvg_cut local[2] = { cut[0], cut[1] };
            local[0].on = local[0].on && i == 0;
            local[1].on = local[1].on && i == n - 1;
            nvg_cone(&h, local, o, d, a, b, u0, du);
        }
        a = b;
    }
    nvg_close(&h, &pass);
    if (!flat && caps == NVG_CAPS_DISK) {
        if (cut[0].on) nvg_disk(&h, o, d, &cut[0], q[0].r, 0.0f);
        if (cut[1].on) nvg_disk(&h, o, d, &cut[1], q[3].r, 1.0f);
    }
    if (!h.hit) return 0;
    *t = (h.hi + shift) / len;
    *u = h.u;
    return 1;
}

#endif
