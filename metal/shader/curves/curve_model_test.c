/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 TheFormidable
 * curve_math.h contra un oráculo de fuerza bruta: la primera entrada del rayo en la unión de muchas esferas (o discos
 * mirando al rayo, si es plana) a lo largo de la curva. Y __nvg_curve sobre una tabla en memoria.
 *   cc -O2 curve_model_test.c -o t -lm && ./t */
#include <assert.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include "../../../shader/nvvm_graphics/air2nvvm/mathlib/curve_rt.c"

#define SAMPLES 4000

static float rnd(float a, float b) { return a + (b - a) * (float)rand() / (float)RAND_MAX; }

/* primera entrada entre SAMPLES esferas; d unitario */
static float oracle(const nvg_cp *q, int flat, nvg_v3 o, nvg_v3 d, float *u)
{
    float best = 1e30f;
    for (int i = 0; i <= SAMPLES; i++) {
        const nvg_cp c = nvg_bezier(q, (float)i / SAMPLES);
        const nvg_v3 m = nvg_sub(o, c.p);
        const float b = nvg_dot(m, d);
        const nvg_v3 p = nvg_sub(m, nvg_scale(d, b));
        const float k = c.r * c.r - nvg_dot(p, p);
        if (k < 0) continue;
        const float t = flat ? -b : -b - sqrtf(k);
        if (t > 0 && t < best) { best = t; *u = (float)i / SAMPLES; }
    }
    return best;
}

static void random_curves(int flat)
{
    int rays = 0, hits = 0, bad = 0;
    for (int n = 0; n < 600; n++) {
        nvg_cp c[4], q[4];
        const unsigned basis = (unsigned)n % 4, count = basis == NVG_BASIS_LINEAR ? 2 : basis == NVG_BASIS_CATMULL_ROM ? 4 : 3 + (n / 4) % 2;
        for (int i = 0; i < 4; i++)
            c[i] = (nvg_cp){ { rnd(-1, 1) + (float)i, rnd(-.6f, .6f), rnd(-.6f, .6f) }, rnd(.04f, .2f) };
        nvg_to_bezier(basis, count, c, q);
        for (int k = 0; k < 60; k++) {
            const nvg_cp aim = nvg_bezier(q, rnd(0, 1));
            const nvg_v3 org = { aim.p.x + rnd(-1, 1), aim.p.y + rnd(-1, 1), aim.p.z - 4 };
            nvg_v3 at = { aim.p.x + rnd(-.2f, .2f), aim.p.y + rnd(-.2f, .2f), aim.p.z };
            const nvg_v3 dir = nvg_sub(at, org);
            const float len = sqrtf(nvg_dot(dir, dir));
            float t = 0, u = 0, ou = 0;
            const float ot = oracle(q, flat, org, nvg_scale(dir, 1 / len), &ou);
            const int got = nvg_curve_hit(q, flat, NVG_CAPS_SPHERE, 3, org, dir, 0, 1e30f, &t, &u);
            rays++;
            if (got != (ot < 1e29f)) bad++;                      /* rozar el borde puede discrepar */
            else if (got) {
                hits++;
                if (!flat && fabsf(t * len - ot) > .02f) bad++;
                if (flat && fabsf(t * len - ot) > .25f) bad++;   /* la cinta no tiene un único punto de entrada */
            }
        }
    }
    printf("%s: %d rayos, %d aciertos, %d discrepancias\n", flat ? "planas" : "redondas", rays, hits, bad);
    assert(hits > rays / 3 && bad * 100 < rays);
}

/* un tubo recto de radio 0,5 sobre el eje x, de 0 a 4 */
static void caps_and_limits(void)
{
    const nvg_cp c[2] = { { { 0, 0, 0 }, .5f }, { { 4, 0, 0 }, .5f } };
    nvg_cp q[4];
    nvg_to_bezier(NVG_BASIS_LINEAR, 2, c, q);
    const nvg_v3 down = { 0, 0, 1 }, along = { 1, 0, 0 }, side = { 2, 0, -3 }, before = { -3, 0, 0 };
    float t, u;
    assert(nvg_curve_hit(q, 0, NVG_CAPS_NONE, 3, side, down, 0, 100, &t, &u) && fabsf(t - 2.5f) < 1e-3f && fabsf(u - .5f) < .05f);
    assert(!nvg_curve_hit(q, 0, NVG_CAPS_NONE, 3, side, down, 2.6f, 100, &t, &u));   /* solo entradas */
    assert(!nvg_curve_hit(q, 0, NVG_CAPS_NONE, 3, side, down, 0, 2.4f, &t, &u));
    const nvg_v3 doble = { 0, 0, 2 };
    assert(nvg_curve_hit(q, 0, NVG_CAPS_NONE, 3, side, doble, 0, 100, &t, &u) && fabsf(t - 1.25f) < 1e-3f);
    assert(nvg_curve_hit(q, 0, NVG_CAPS_SPHERE, 3, before, along, 0, 100, &t, &u) && fabsf(t - 2.5f) < 1e-3f && u == 0);
    assert(nvg_curve_hit(q, 0, NVG_CAPS_DISK, 3, before, along, 0, 100, &t, &u) && fabsf(t - 3) < 1e-3f && u == 0);
    assert(!nvg_curve_hit(q, 0, NVG_CAPS_NONE, 3, before, along, 0, 100, &t, &u));   /* tubo abierto */
    assert(nvg_curve_hit(q, 0, NVG_CAPS_NONE, 0, before, along, 0, 100, &t, &u));    /* extremos interiores */
    assert(nvg_curve_hit(q, 1, NVG_CAPS_NONE, 3, side, down, 0, 100, &t, &u) && fabsf(t - 3) < 1e-3f);
}

static void table_lookup(void)
{
    static float points[] = { 0, 0, 0, 4, 0, 0, 8, 0, 0 }, radii[] = { .5f, .5f, .5f };
    static unsigned short indices[] = { 0, 1 };
    static struct entry geom[1];
    static u64 header[32 + 1], slots[1];
    geom[0] = (struct entry){ (u64)(uintptr_t)points, (u64)(uintptr_t)radii, (u64)(uintptr_t)indices, 12, 4,
                              NVG_BASIS_LINEAR | 2u << 2, 2 };
    slots[0] = (u64)(uintptr_t)geom | 2u;
    header[0] = (u64)(uintptr_t)slots;
    const u64 as = (u64)(uintptr_t)&header[32];
    float t, u;
    assert(__nvg_curve(as, 0, 0, 0, 0, 2, 0, -3, 0, 0, 1, 0, 100, 0, &t, &u) == 1 && fabsf(t - 2.5f) < 1e-3f);
    assert(__nvg_curve(as, 0, 0, 0, 1, 6, 0, -3, 0, 0, 1, 0, 100, 0, &t, &u) == 1);
    assert(__nvg_curve(as, 0, 0, 0, 0, -3, 0, 0, 1, 0, 0, 0, 100, 0, &t, &u) == 2);  /* extremo sin remate */
    assert(__nvg_curve(as, 0, 0, 0, 2, 2, 0, -3, 0, 0, 1, 0, 100, 0, &t, &u) == 2);
    geom[0].flags = 0;
    assert(__nvg_curve(as, 0, 0, 0, 0, 2, 0, -3, 0, 0, 1, 0, 100, 0, &t, &u) == 0);
    header[0] = 0;
    assert(__nvg_curve(as, 0, 0, 0, 0, 2, 0, -3, 0, 0, 1, 0, 100, 0, &t, &u) == 0);
}

/* un segmento que se mueve de z = 0 a z = 2 entre los tiempos 0 y 1 */
static void motion(void)
{
    static struct { float start, end; u32 keys, bytes; float k[2][8]; } m = { 0, 1, 2, 32,
        { { 0, 0, 0, 4, 0, 0, .5f, .5f }, { 0, 0, 2, 4, 0, 2, .5f, .5f } } };
    static unsigned indices[] = { 0 };
    static struct entry geom[1];
    static u64 header[33], slots[1];
    geom[0] = (struct entry){ (u64)(uintptr_t)m.k, (u64)(uintptr_t)&m.k[0][6], (u64)(uintptr_t)indices, 12, 4,
                              NVG_BASIS_LINEAR | 2u << 2 | INDEX32 | MOTION | MOTION_CURVES, 1 };
    slots[0] = (u64)(uintptr_t)geom;
    header[0] = (u64)(uintptr_t)slots;
    const u64 as = (u64)(uintptr_t)&header[32];
    float t, u;
    assert(__nvg_curve(as, 0, 0, 0, 0, 2, 0, -3, 0, 0, 1, 0, 100, .5f, &t, &u) == 1 && fabsf(t - 3.5f) < 1e-3f);
    assert(__nvg_curve(as, 0, 0, 0, 0, 2, 0, -3, 0, 0, 1, 0, 100, 7, &t, &u) == 1 && fabsf(t - 4.5f) < 1e-3f);
    geom[0].flags |= VANISH_END;
    assert(__nvg_curve(as, 0, 0, 0, 0, 2, 0, -3, 0, 0, 1, 0, 100, 7, &t, &u) == 2);
}

int main(void)
{
    caps_and_limits();
    table_lookup();
    motion();
    random_curves(0);
    random_curves(1);
    puts("PASS curve_model_test");
    return 0;
}
