/* SPDX-License-Identifier: GPL-3.0-only */
/* Cuadros por segundo de la app que presenta, para un panel externo (NVMetrics). Cada present anota su duración; una vez
 * por segundo sale un estado de 64 bits: fps x10, media y 1 % peor del tiempo de cuadro (centésimas de ms) y el segundo
 * (16 bits, reloj de arranque). El 1 % peor es la media del 1 % más lento de los últimos 1000 cuadros. Si la app tiene
 * varias superficies cuenta una sola: la primera, hasta que calle 1 s. Funciones puras (test_frame_stats.c). */
#ifndef NVG_FRAME_STATS_H
#define NVG_FRAME_STATS_H
#include <stdint.h>

#define NVG_FRAMES_KEPT 1000
#define NVG_SECOND 1000000000ull

struct nvg_frames {
    const void *key;
    uint64_t last, window;                   /* ns del último present y del comienzo de la ventana */
    uint32_t frames, n, pos, us[NVG_FRAMES_KEPT];
};

static inline uint64_t nvg_frames_field(uint64_t v) { return v > 0xffff ? 0xffff : v; }

/* un present de `key` en `now`; 1 y *state cuando se cierra una ventana de un segundo */
static inline int nvg_frames_add(struct nvg_frames *f, const void *key, uint64_t now, uint64_t *state)
{
    const int quiet = !f->last || now - f->last > NVG_SECOND;
    if (key != f->key && !quiet) return 0;
    if (key != f->key || quiet) {            /* otra superficie, o vuelta de una pausa: se empieza de cero */
        if (key != f->key) f->n = f->pos = 0;
        f->key = key; f->last = f->window = now; f->frames = 0;
        return 0;
    }
    f->us[f->pos] = (uint32_t)((now - f->last) / 1000);
    f->pos = (f->pos + 1) % NVG_FRAMES_KEPT;
    if (f->n < NVG_FRAMES_KEPT) f->n++;
    f->last = now;
    f->frames++;
    const uint64_t span = now - f->window;
    if (span < NVG_SECOND) return 0;
    /* la suma de los `worst` mayores (como mucho 10 de 1000): se apartan en una pasada, sin ordenar los demás */
    const uint32_t worst = (f->n + 99) / 100;
    uint32_t top[NVG_FRAMES_KEPT / 100] = { 0 };   /* de menor a mayor */
    for (uint32_t i = 0; i < f->n; i++) {
        const uint32_t v = f->us[i];
        if (v <= top[0]) continue;
        uint32_t k = 1;
        for (; k < worst && top[k] < v; k++) top[k - 1] = top[k];
        top[k - 1] = v;
    }
    uint64_t sum = 0;
    for (uint32_t i = 0; i < worst; i++) sum += top[i];
    const uint64_t fps10 = nvg_frames_field((f->frames * 10ull * NVG_SECOND + span / 2) / span),
                   avg = nvg_frames_field(span / f->frames / 10000), low = nvg_frames_field(sum / worst / 10);
    *state = fps10 | avg << 16 | low << 32 | (now / NVG_SECOND & 0xffff) << 48;
    f->window = now;
    f->frames = 0;
    return 1;
}
#endif
