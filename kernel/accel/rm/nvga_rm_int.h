/* SPDX-License-Identifier: GPL-3.0-only
 * NVGA: what nvga_rm.c and nvga_ce.c share. Private to rm/ (it includes NVIDIA's headers); static inline so that the
 * kext defines no global outside the nvga_ C API (D-K23).
 */
#ifndef NVGA_RM_INT_H
#define NVGA_RM_INT_H

#include "nvga_rm.h"

#include "nvtypes.h"
#include "nvstatus.h"
#include "nvos.h"
#include "nvmisc.h"
#include "nv-kernel-rmapi-ops.h"
#include "nv-modeset-interface.h"

static inline nvidia_modeset_rm_ops_t *nvga_ops_of(struct nvga_rm *rm)
{
    return (nvidia_modeset_rm_ops_t *) (void *) rm->rm_ops;
}

static inline void nvga_zero(void *p, unsigned long n)
{
    volatile unsigned char *b = p;   /* volatile: never turned into a call the kext would have to define */
    while (n--) *b++ = 0;
}

static inline void nvga_lg(struct nvga_rm *rm, const char *what, uint64_t a, uint64_t b)
{
    if (rm->sys.log)
        rm->sys.log(rm->sys.ctx, what, a, b);
}

/* Not while the GPU sleeps (NVGRM's gate, nvg_rm_ptrs.h). 1: inside, leave after. Past the bound the call goes on,
 * as before there was a gate. */
#define NVGA_PM_WAIT_MS 10000u
static inline int nvga_pm_enter(struct nvga_rm *rm)
{
    return rm->ptrs.pm_enter ? rm->ptrs.pm_enter(NVGA_PM_WAIT_MS) : 0;
}

static inline void nvga_call(struct nvga_rm *rm, nvidia_kernel_rmapi_ops_t *o)
{
    const int in = nvga_pm_enter(rm);
    nvga_ops_of(rm)->op(rm->sp, o);
    if (in)
        rm->ptrs.pm_leave();
}

static inline uint32_t nvga_rm_alloc(struct nvga_rm *rm, uint32_t parent, uint32_t obj, uint32_t cls, void *params)
{
    nvidia_kernel_rmapi_ops_t o;
    nvga_zero(&o, sizeof o);
    o.op = NV04_ALLOC;
    o.params.alloc.hRoot = rm->h_client;
    o.params.alloc.hObjectParent = parent;
    o.params.alloc.hObjectNew = obj;
    o.params.alloc.hClass = cls;
    o.params.alloc.pAllocParms = NV_PTR_TO_NvP64(params);
    nvga_call(rm, &o);
    return o.params.alloc.status;
}

static inline uint32_t nvga_rm_free(struct nvga_rm *rm, uint32_t parent, uint32_t obj)
{
    nvidia_kernel_rmapi_ops_t o;
    nvga_zero(&o, sizeof o);
    o.op = NV01_FREE;
    o.params.free.hRoot = rm->h_client;
    o.params.free.hObjectParent = parent;
    o.params.free.hObjectOld = obj;
    nvga_call(rm, &o);
    return o.params.free.status;
}

static inline uint32_t nvga_rm_control(struct nvga_rm *rm, uint32_t obj, uint32_t cmd, void *params, uint32_t size)
{
    nvidia_kernel_rmapi_ops_t o;
    nvga_zero(&o, sizeof o);
    o.op = NV04_CONTROL;
    o.params.control.hClient = rm->h_client;
    o.params.control.hObject = obj;
    o.params.control.cmd = cmd;
    o.params.control.params = NV_PTR_TO_NvP64(params);
    o.params.control.paramsSize = size;
    nvga_call(rm, &o);
    return o.params.control.status;
}

static inline uint32_t nvga_new_handle(struct nvga_rm *rm)
{
    /* 0x4e47xxxx: NVGA's objects under its own client; the RM refuses a handle already in use, so a wrap that
     * reached a live one fails, never aliases: the caller takes the next one (nvga_handle_taken) */
    uint32_t h = 0x4e470000u | (rm->next_handle++ & 0xffffu);
    if ((h & 0xffffu) == 0)
        h = 0x4e470000u | (rm->next_handle++ & 0xffffu);
    return h;
}

/* The 16-bit counter wraps after 65536 handles with old objects still alive (K1 28-dic, 68 min up: allocations
 * and dups refused 0x19, surfaces left without video memory): try the next handle, at most once around. */
static inline int nvga_handle_taken(uint32_t st, uint32_t *tries)
{
    return st == NV_ERR_INSERT_DUPLICATE_NAME && ++*tries < 0x10000u;
}

/* A writer's semaphore value, read the way nvidia-drm reads it (__nv_drm_get_semsurf_ctx_seqno): 64-bit, or with
 * 32-bit GPU semaphores the max-submitted word first, then the value. */
static inline uint64_t nvga_sem_value(const struct nvga_rm_sem *e)
{
    if (!e->max_map)
        return *(volatile uint64_t *) (uintptr_t) (e->map + e->off);
    uint64_t max = *(volatile uint64_t *) (uintptr_t) (e->max_map + e->max_off);
    __asm__ __volatile__("" ::: "memory");
    uint64_t v = *(volatile uint32_t *) (uintptr_t) (e->map + e->off);
    if ((max & 0xffffffffull) < v)
        max -= 0x100000000ull;
    return v | (max & 0xffffffff00000000ull);
}

#define NVGA_RM_HEAP_OWNER 0x4e564741u   /* 'NVGA': the heap owner id of NVGA's allocations */
#define NVGA_CE_USE_BAR1   0xffffffffu   /* nvga_ce_copy: copy through BAR1 instead                      */

/* nvga_ce.c, for nvga_rm.c */
uint32_t nvga_ce_copy(struct nvga_rm *rm, struct nvga_rm_mem *m, uint64_t sys_cookie, uint64_t bytes, int to_vram);
/* 0.6.43: as nvga_ce_copy, converting the row pitch (backend copy_rows). NVGA_CE_USE_BAR1 as nvga_ce_copy. */
uint32_t nvga_ce_copy_rows(struct nvga_rm *rm, struct nvga_rm_mem *m, uint64_t sys_cookie, uint32_t sys_pitch,
                           uint32_t vram_pitch, uint32_t row_bytes, uint32_t rows, int to_vram);
void     nvga_ce_forget_mem(struct nvga_rm *rm, struct nvga_rm_mem *m);   /* unmap its GPU VA, before the free */
/* P7: nvga_rm_blit through the copy engine (arguments already checked; s NULL for a fill). NVGA_CE_USE_BAR1 when the
 * caller should blit through BAR1 instead. */
uint32_t nvga_ce_blit(struct nvga_rm *rm, struct nvga_rm_mem *d, struct nvga_rm_mem *s, const struct nvga_rm_blit *b);
void     nvga_ce_close(struct nvga_rm *rm);
/* Disarm NVGA's waiters on semaphore surface h before it is freed (after_free 0), and forget the orphans the RM
 * deleted with it (after_free 1). */
void     nvga_rm_waiters_drop(struct nvga_rm *rm, uint32_t h, int after_free);
/* 1 once `value` is reached; 0 not yet (*err set to a status to give up with). */
typedef int (*nvga_reached_fn)(struct nvga_rm *rm, uint32_t arg, uint64_t value, uint32_t *err);
uint32_t nvga_rm_wait(struct nvga_rm *rm, uint32_t h_surface, uint64_t index, uint64_t value, uint64_t timeout_ns,
                      uint64_t poll_ns, nvga_reached_fn reached, uint32_t arg);

#endif
