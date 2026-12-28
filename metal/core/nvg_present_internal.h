/* SPDX-License-Identifier: GPL-3.0-only */
/* Shared by nvg_present.c (NVGA's routes) and nvg_present_p3.c (the CPU route): not part of nvg_present.h. */
#ifndef NVG_PRESENT_INTERNAL_H
#define NVG_PRESENT_INTERNAL_H
#include "nvg_present.h"
#include "nvg_device_internal.h"
#include "nvg_present_records.h"
#include <stdatomic.h>

/* ---- the device's presentation state (slot NVG_EXT_PRESENT) ------------------------------------------------------- */
struct nvg_lost_hold { uint32_t surface, plane, hold; };
struct present_dev {
    atomic_int refs;                   /* the device, and every command buffer whose holds are still out */
    pthread_mutex_t mu;                /* everything below */
    int attached;                      /* a kernel side is attached (NVGA's, or only the CPU's for route P3) */
    int full;                          /* ... and it has NVGA's functions: routes P1 and P2 are possible */
    struct nvg_present_kernel k;
    struct nvg_surface_texture *list;
    struct idle_import *idle;          /* P1 imports no texture holds now, newest first */
    int closing;                       /* the device is going: nothing more is kept idle */
    struct { uint32_t surface, plane; } stuck[16];   /* planes whose writer outlived the wait (wait_foreign_writers) */
    uint32_t nstuck;
    struct nvg_present_stats st;
    uint32_t logged;                   /* kinds of refusal already logged (one line each) */
    struct own_hold { uint32_t surface, plane, n; } *own;   /* this device's holds still out, by plane */
    size_t nown, capown;
    struct nvg_cq *cq;                 /* the copy route's command buffers (copies in), made at the first one */
    struct nvg_buffer_view *views;     /* textures over a buffer by the copy route (nvg_present_buffer_view_create) */
    struct nvg_cpu_source *cpu_sources;   /* textures the CPU fills from an IOSurface before each use (nvg_present_cpu_source_add) */
    atomic_int rb_hooked;              /* B5 hooks registered */
    struct nvg_lost_hold *lost;        /* write holds nothing could release: the rebuild does, the old device being gone */
    size_t nlost, caplost;
};
struct nvg_cpu_source {
    struct nvg_texture *tex;           /* not owned */
    void (*refresh)(void *);
    void *arg;
    struct nvg_cpu_source *next;
};
/* A texture over a buffer whose rows the driver cannot alias (row pitch other than its 128 B, or memory offset it cannot
 * bind: K1 0648, 159 refusals in WindowServer of pitch 32/64/192/1984): the image is the device's own and the buffer's
 * rows are copied in before each command buffer that uses it, and back at its end when it wrote it (around the commit). */
struct nvg_buffer_view {
    struct nvg_texture *tex;
    struct nvg_buffer *buf;            /* the app's buffer (not owned: the texture keeps it alive) */
    uint64_t off;
    uint32_t row_texels;
    struct nvg_buffer_view *next;
};

/* An imported plane between two textures of it. Its surface stays retained, so the id cannot name another one. */
struct idle_import {
    VkDeviceMemory memory;
    uint32_t surface, plane, block, seed;
    uint64_t bytes, alloc, idle_ns;
    void *owner;
    int stale;
    struct idle_import *next;
};

enum { LOG_IMPORT = 1, LOG_OPEN = 2, LOG_DIRTY = 4, LOG_MOVED = 8, LOG_RELEASE = 16, LOG_STATE = 32, LOG_SEED = 64,
       LOG_REFRESH_MOVED = 128, LOG_NOT_OWNER = 256, LOG_COMPOSITOR = 512, LOG_READER = 1024, LOG_CPU_IN = 2048,
       LOG_CPU_OUT = 4096, LOG_CPU_DIRECT = 8192, LOG_CPU_DIRECT_NO = 16384 };
struct p3_out { struct nvg_surface_texture *st; struct nvg_buffer *b; int locked; };   /* locked: direct, the write lock is out */
struct p3_after { void (*fn)(void *); void *ctx; };
struct p3_cmd {                         /* the command buffer's P3 work after the GPU (slot NVG_EXT_PRESENT of the command) */
    atomic_int refs;                    /* the command (until released) and the completion handler */
    struct nvg_device *d;
    struct present_dev *pd;             /* referenced for the life of this */
    struct p3_out *outs; size_t nouts, capouts;
    struct p3_after *after; size_t nafter, capafter;
    int armed;
};

int nvg_present_format(uint32_t mtl, uint32_t *vk, uint32_t *bytes, uint32_t *block_w, uint32_t *block_h, const char **name);
void nvg_args_nocopy_destroy(struct nvg_device *d, struct nvg_buffer *b, struct nvg_nocopy *nc, void (*done)(void *ctx),
                             void *ctx) __attribute__((weak));
struct present_dev *pd_of(struct nvg_device *d, int make);
void pd_unref(struct present_dev *pd);
__attribute__((format(printf, 3, 4))) void say_once(struct present_dev *pd, uint32_t kind, const char *fmt, ...);
uint64_t now_ns(void);
void st_free_memory(struct nvg_device *d, struct nvg_surface_texture *st);
int p3_create(struct nvg_device *d, struct present_dev *pd, const struct nvg_present_kernel *k,
              const struct nvg_texture_desc *desc, const struct nvg_surface_plane *p, const char *prior,
              struct nvg_surface_texture **out, char *why, size_t why_len);
void p3_free_all(struct nvg_device *d, struct present_dev *pd);
void p3_trim(struct nvg_device *d, struct present_dev *pd);
void p3_unuse(struct nvg_device *d, struct present_dev *pd, struct nvg_surface_texture *st);
void p3_evict(struct nvg_device *d, struct present_dev *pd, int force);
int p3_copies(struct present_dev *pd, struct nvg_cmd *c, struct nvg_hz *local, char *why, size_t why_len);
void p3cmd_unref(struct p3_cmd *pc);
void p3_done(void *ctx, struct nvg_cb *cb);
int same_desc(const struct nvg_texture_desc *a, const struct nvg_texture_desc *b);
#endif
