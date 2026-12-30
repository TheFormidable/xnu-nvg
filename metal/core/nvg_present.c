/* SPDX-License-Identifier: GPL-3.0-only */
/* nvg-core presentation (nvg_present.h): IOSurface textures over NVGA's video memory and the write holds. */
#define _POSIX_C_SOURCE 200809L
#include "nvg_present.h"
#include "nvg_live.h"
#include "nvg_device_internal.h"
#include "nvg_present_records.h"
#include "nvg_surface_rules.h"
#include "nvg_present_internal.h"
#include <errno.h>
#include <stdarg.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* this device's own holds on a plane (under pd->mu): a reader never waits for itself, its queue orders its writes */
static void st_destroy_now(struct nvg_device *d, struct nvg_surface_texture *st);
static void idle_trim(struct nvg_device *d, struct present_dev *pd, int force);
static void free_memory(struct nvg_device *d, void *arg);
static uint32_t *own_slot(struct present_dev *pd, uint32_t surface, uint32_t plane, int make)
{
    for (size_t i = 0; i < pd->nown; i++)
        if (pd->own[i].surface == surface && pd->own[i].plane == plane) return &pd->own[i].n;
    if (!make || nvg_grow((void **)&pd->own, &pd->capown, pd->nown + 1, sizeof *pd->own)) return NULL;
    pd->own[pd->nown] = (struct own_hold){ surface, plane, 0 };
    return &pd->own[pd->nown++].n;
}

/* the resource id the command buffer's tracker knows the texture or buffer by */
static nvg_rid rid_of(const struct nvg_surface_texture *st) { return st->tex ? st->tex->rid : st->buf->rid; }

void pd_unref(struct present_dev *pd)
{
    if (atomic_fetch_sub(&pd->refs, 1) != 1) return;
    free(pd->own);
    pthread_mutex_destroy(&pd->mu);
    free(pd);
}
static void *pd_make(struct nvg_device *d)
{
    (void)d;
    struct present_dev *pd = calloc(1, sizeof *pd);
    if (!pd) return NULL;
    atomic_init(&pd->refs, 1);
    pthread_mutex_init(&pd->mu, NULL);
    return pd;
}
static void pd_destroy(struct nvg_device *d, void *p)
{
    struct present_dev *pd = p;
    /* textures the frontal never destroyed: their images and memory go with the device (the GPU is idle) */
    pthread_mutex_lock(&pd->mu);
    pd->closing = 1;
    pthread_mutex_unlock(&pd->mu);
    p3_free_all(d, pd);
    while (pd->list) st_destroy_now(d, pd->list);
    while (pd->views) { struct nvg_buffer_view *v = pd->views; pd->views = v->next; nvg_texture_destroy(d, v->tex); free(v); }
    while (pd->cpu_sources) { struct nvg_cpu_source *c = pd->cpu_sources; pd->cpu_sources = c->next; free(c); }
    free(pd->lost); pd->lost = NULL; pd->nlost = pd->caplost = 0;
    idle_trim(d, pd, 1);
    if (pd->cq) nvg_cq_destroy(pd->cq);
    pd_unref(pd);
}
static int rb_can(struct nvg_device *d, void *p, char *why, size_t n);
static void rb_detach(struct nvg_device *d, void *p);
static int rb_attach(struct nvg_device *d, void *p);
struct present_dev *pd_of(struct nvg_device *d, int make)
{
    struct present_dev *pd = nvg_dev_ext(d, NVG_EXT_PRESENT, make ? pd_make : NULL, pd_destroy);
    /* B5 hooks once (not in pd_make: nvg_dev_ext holds d->mu, which nvg_dev_ext_rebuild takes) */
    if (pd && !atomic_load(&pd->rb_hooked) && !atomic_exchange(&pd->rb_hooked, 1)) nvg_dev_ext_rebuild(d, NVG_EXT_PRESENT, rb_can, rb_detach, rb_attach);
    return pd;
}

/* one line per kind of refusal, so a frame loop that keeps failing does not flood the log */
void say_once(struct present_dev *pd, uint32_t kind, const char *fmt, ...)
{
    int first;
    pthread_mutex_lock(&pd->mu);
    first = !(pd->logged & kind); pd->logged |= kind;
    pthread_mutex_unlock(&pd->mu);
    if (!first || !pd->k.log) return;
    char t[256];
    va_list a; va_start(a, fmt); vsnprintf(t, sizeof t, fmt, a); va_end(a);
    pd->k.log(pd->k.ctx, t);
}

static int commit_hook(struct nvg_cmd *c)
{
    char why[256] = "";
    const int r = nvg_present_commit(c, why, sizeof why);
    if (r >= 0) return 0;
    if (r == -2) nvg_cmd_fail(c, -1, "presentation: %s", why);
    else nvg_cmd_fail(c, -1, "presentation: no memory for the IOSurface write holds");
    return -1;
}

int nvg_present_attach(struct nvg_device *d, const struct nvg_present_kernel *k)
{
    struct present_dev *pd = pd_of(d, 1);
    if (!pd || !k || !k->seed) return -1;
    /* NVGA's functions all or none; none leaves only the CPU route, which needs the CPU's side of the surface */
    const int some = k->vram_fd || k->vram_fd_close || k->surf_state || k->surf_dirty || k->hold || k->refresh;
    const int full = k->vram_fd && k->vram_fd_close && k->surf_state && k->surf_dirty && k->hold && k->refresh;
    if (some && !full) return -1;
    if (!some && !(k->cpu_begin && k->cpu_end)) return -1;
    pthread_mutex_lock(&pd->mu);
    int rc = 0;
    if (pd->attached && memcmp(&pd->k, k, sizeof *k)) rc = -1;
    else { pd->k = *k; pd->attached = 1; pd->full = full; }
    pthread_mutex_unlock(&pd->mu);
    if (!rc) nvg_dev_commit_hook(d, NVG_EXT_PRESENT, commit_hook);   /* every command buffer may write an IOSurface */
    return rc;
}

struct nvg_present_stats nvg_present_stats(struct nvg_device *d)
{
    struct nvg_present_stats s = { 0 };
    struct present_dev *pd = pd_of(d, 0);
    if (!pd) return s;
    pthread_mutex_lock(&pd->mu); s = pd->st; pthread_mutex_unlock(&pd->mu);
    return s;
}


#include "nvg_present_importar.inc"
#include "nvg_present_buffers.inc"
#include "nvg_present_retenciones.inc"
