/* SPDX-License-Identifier: GPL-3.0-only
 * Host test of nvga_ce.c (NVGA A4, D-A12) against a recording double of the RM ops (test only: the kext always talks to
 * NVGRM's real rm_kernel_rmapi_op and the real GPU). The double keeps the objects NVGA allocates with their exact
 * parameters, backs memory with host memory, keeps the GPU VA mappings, and, when NVGA sleeps, decodes what NVGA put in
 * the GPFIFO and the pushbuffer (only after the doorbell was rung with the channel's token): host semaphore releases,
 * SET_OBJECT, and the CE's pitch-linear copies, refusing anything else. A semaphore surface bound to the channel calls
 * its registered waiters back after a NON_STALL_INTERRUPT, as sem_surf.c does. Faults are injected per test.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "nvga_rm.h"
#include "nvtypes.h"
#include "nvstatus.h"
#include "nvos.h"
#include "nvmisc.h"
#include "class/cl0000.h"
#include "class/cl0002.h"
#include "class/cl003e.h"
#include "class/cl0040.h"
#include "class/cl0070.h"
#include "class/cl0071.h"
#include "class/cl0080.h"
#include "class/cl00da.h"
#include "class/cl2080.h"
#include "class/cl2080_notification.h"
#include "class/cl50a0.h"
#include "class/clb0b5sw.h"
#include "class/clc361.h"
#include "class/clc661.h"
#include "class/clca6f.h"
#include "class/clcab5.h"
#include "alloc/alloc_channel.h"
#include "nvgputypes.h"
#include "ctrl/ctrl0000/ctrl0000gpu.h"
#include "ctrl/ctrl0080/ctrl0080gpu.h"
#include "ctrl/ctrl00da.h"
#include "ctrl/ctrl2080/ctrl2080bus.h"
#include "ctrl/ctrl2080/ctrl2080ce.h"
#include "ctrl/ctrl2080/ctrl2080fb.h"
#include "ctrl/ctrl2080/ctrl2080gpu.h"
#include "ctrl/ctrl906f.h"
#include "ctrl/ctrla06f/ctrla06fgpfifo.h"
#include "ctrl/ctrlc36f.h"
#include "nv-kernel-rmapi-ops.h"
#include "nv-modeset-interface.h"

static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { fails++; fprintf(stderr, "%s:%d: CHECK(%s)\n", __FILE__, __LINE__, #c); } } while (0)
static void gpu_error(const char *what, uint64_t a);

/* ---- the double ---- */
#define KCLIENT   0xc1d00042u
#define GPU_ID    0x2d83u
#define TOKEN     0x00c0ffeeu
#define CLASS_ENG 0x0a00cab5u
#define PB_RESERVE 0x0000012345600000ull   /* above 2^40: PB_EXTENDED_BASE 1, GET_HI 0x23 */
#define WRITER_CLIENT 0xc1d0aaaau
#define WRITER_SURF   0x77u
#define MAXOBJ 256
#define MAXMAP 64

struct obj {
    uint32_t h, parent, cls, live;
    unsigned char *mem; uint64_t bytes;    /* memory objects: host backing */
    uint32_t attr, attr2, flags, type;     /* NV_MEMORY_ALLOCATION_PARAMS as given */
    uint64_t va_offset, va_size;           /* NV50_MEMORY_VIRTUAL: the reserved range */
    uint32_t sem_mem;                      /* NV_SEMAPHORE_SURFACE: its memory handle */
};
struct map { uint32_t live, h_dma, h_mem, flags; uint64_t va, bytes; unsigned char *mem; };
struct waiter { int live; uint32_t surf; uint64_t index, value; NVOS10_EVENT_KERNEL_CALLBACK_EX *cb; };

static struct {
    struct obj o[MAXOBJ]; unsigned nobj;
    unsigned os_descs;   /* PA4 */
    struct map m[MAXMAP];
    uint64_t next_va;
    unsigned cpu_maps, cpu_unmaps, gpu_maps, gpu_unmaps;
    uint32_t fail_class, fail_cmd, fail_status;          /* inject: this alloc class or control fails */
    uint64_t fail_sys_bytes;                              /* inject: system memory of this size is refused */
    uint32_t sem_caps, sem_size;
    int coherent, no_callbacks, hang, raise_error, lost_doorbell;
    /* what NVGA sent */
    NV_CHANNEL_ALLOC_PARAMS ch; uint32_t ch_parent, ch_class, h_channel;
    NVB0B5_ALLOCATION_PARAMETERS cep; uint32_t ce_parent, h_ce, ce_class;
    NV_CONTEXT_DMA_ALLOCATION_PARAMS ctxdma; uint32_t h_ctxdma;
    NV_MEMORY_VIRTUAL_ALLOCATION_PARAMS vas; uint32_t h_vas, vas_parent;
    NV_MEMORY_ALLOCATION_PARAMS pbva, userd; uint32_t h_pbva, h_userd;
    NV_HOPPER_USERMODE_A_PARAMS um; uint32_t h_usermode, um_parent, um_class;
    NV_SEMAPHORE_SURFACE_ALLOC_PARAMETERS ssp; uint32_t h_semsurf, ss_parent;
    uint32_t bind_engine, scheduled, token_index, bound_channel, bound_index, unbound, ceid_queries;
    /* the GPU */
    uint32_t gp_get, ext_base, subch4_obj, ce_in_hi, ce_in_lo, ce_out_hi, ce_out_lo, ce_len, remap_b, remap_comp; uint32_t ce_pin, ce_pout, ce_lines, multi;   /* 0.6.43: multi-line copies */
    unsigned fills;
    uint32_t sem_lo, sem_hi, pay_lo, pay_hi;
    unsigned launches, releases, nonstall, kicks_seen, gpu_errors;
    uint64_t copied;
    uint32_t first_words[32]; unsigned nfirst;           /* the words of the first push that held a LAUNCH_DMA */
    /* waiters */
    struct waiter w[64];
    unsigned registers, unregisters, callbacks, already, fail_unregister_once;
    uint32_t writer_mem;                                  /* the writer's semaphore memory (hold tests) */
    uint64_t writer_target; unsigned writer_after;        /* in sleep: the writer reaches target after N sleeps */
    /* clock */
    uint64_t clock; unsigned sleeps, wakes;
} R;

static void reset(void)
{
    for (unsigned i = 0; i < R.nobj; i++) if (R.o[i].cls != NV01_MEMORY_SYSTEM_OS_DESCRIPTOR) free(R.o[i].mem);   /* PA4: those are SYS's */
    memset(&R, 0, sizeof R);
    R.fail_class = ~0u; R.fail_cmd = ~0u; R.fail_status = NV_ERR_NO_MEMORY;
    R.sem_caps = NV2080_CTRL_FB_GET_SEMAPHORE_SURFACE_LAYOUT_CAPS_64BIT_SEMAPHORES_SUPPORTED; R.sem_size = 16;
    R.coherent = 1; R.next_va = 0x0000000200000000ull; R.clock = 1000;
}

static struct obj *obj(uint32_t h)
{
    for (unsigned i = 0; i < R.nobj; i++) if (R.o[i].live && R.o[i].h == h) return &R.o[i];
    return 0;
}
static unsigned live_objects(void) { unsigned n = 0; for (unsigned i = 0; i < R.nobj; i++) n += R.o[i].live; return n; }
static unsigned live_maps(void) { unsigned n = 0; for (unsigned i = 0; i < MAXMAP; i++) n += R.m[i].live; return n; }
static struct obj *add(uint32_t h, uint32_t parent, uint32_t cls)
{
    if (R.nobj == MAXOBJ || obj(h)) return 0;
    struct obj *o = &R.o[R.nobj++];
    memset(o, 0, sizeof *o); o->h = h; o->parent = parent; o->cls = cls; o->live = 1;
    return o;
}
static void kill(uint32_t h)
{
    for (unsigned i = 0; i < R.nobj; i++)
        if (R.o[i].live && R.o[i].parent == h && R.o[i].h != h) kill(R.o[i].h);   /* children go with it */
    struct obj *o = obj(h);
    if (!o) return;
    for (unsigned i = 0; i < MAXMAP; i++) if (R.m[i].live && (R.m[i].h_mem == h || R.m[i].h_dma == h)) R.m[i].live = 0;
    for (unsigned i = 0; i < 64; i++) if (R.w[i].live && R.w[i].surf == h) R.w[i].live = 0;   /* sem_surf.c */
    o->live = 0;
}

static unsigned char *translate(uint64_t va, uint64_t n)
{
    for (unsigned i = 0; i < MAXMAP; i++)
        if (R.m[i].live && va >= R.m[i].va && va + n <= R.m[i].va + R.m[i].bytes) return R.m[i].mem + (va - R.m[i].va);
    return 0;
}

static uint64_t sem_value(uint32_t surf, uint64_t index)
{
    struct obj *s = obj(surf), *m = s ? obj(s->sem_mem) : 0;
    return m ? *(uint64_t *) (m->mem + index * R.sem_size) : 0;
}
static void fire(uint32_t surf)
{
    for (unsigned i = 0; i < 64; i++)
        if (R.w[i].live && R.w[i].surf == surf && sem_value(surf, R.w[i].index) >= R.w[i].value) {
            R.w[i].live = 0; R.callbacks++;
            R.w[i].cb->func(R.w[i].cb->arg, 0, surf, 0, 0);
        }
}

/* The GPU: everything between GP_GET and GPPut, once the doorbell carries the token. */
static void gpu_step(void)
{
    struct obj *ch = obj(R.h_channel), *ud = obj(R.h_userd), *um = obj(R.h_usermode);
    if (!ch || !ud || !um || !R.scheduled || R.hang) return;
    if (R.raise_error) {                                  /* a fault: the RM's RC path writes the error notifier */
        struct obj *n = obj(R.ctxdma.hMemory);
        if (n) { ((NvNotification *) n->mem)[0].status = 0xffff; ((NvNotification *) n->mem)[0].info32 = 0x1f; }
        return;
    }
    uint32_t put = *(volatile uint32_t *) (ud->mem + 0x8c);
    if (put == R.gp_get) return;
    if (put >= R.ch.gpFifoEntries) { gpu_error("GPPut past the GPFIFO", put); R.hang = 1; return; }
    uint32_t *bell = (uint32_t *) (um->mem + 0x90);
    if (*bell != TOKEN) { if (!R.lost_doorbell) gpu_error("GPPut moved without the doorbell", put); return; }
    *bell = 0;
    R.kicks_seen++;
    unsigned char *gpf = translate(R.ch.gpFifoOffset, R.ch.gpFifoEntries * 8ull);
    if (!gpf) { gpu_error("GPFIFO not mapped", R.ch.gpFifoOffset); return; }
    int nonstall = 0;
    while (R.gp_get != put) {
        uint32_t *e = (uint32_t *) (gpf + 8ull * R.gp_get);
        R.gp_get = (R.gp_get + 1) & (R.ch.gpFifoEntries - 1);
        uint32_t len = (e[1] >> 10) & 0x1fffff;
        if (len == 0) {                                   /* control entry */
            if ((e[1] & 0xff) == 4) R.ext_base = (e[0] >> 8) & 0x1ffff;
            else if ((e[1] & 0xff) != 0) gpu_error("unknown GPFIFO control opcode", e[1]);
            continue;
        }
        uint64_t va = ((uint64_t) R.ext_base << 40) | ((uint64_t) (e[1] & 0xff) << 32) | (e[0] & ~3u);
        uint32_t *p = (uint32_t *) translate(va, len * 4ull);
        if (!p) { gpu_error("pushbuffer segment not mapped", va); return; }
        int has_launch = 0;
        for (uint32_t i = 0; i < len; ) {
            uint32_t h = p[i++];
            if ((h >> 29) != 1) { gpu_error("not an incrementing method header", h); return; }
            uint32_t count = (h >> 16) & 0x1fff, subch = (h >> 13) & 7, addr = (h & 0xfff) << 2;
            for (uint32_t k = 0; k < count; k++, addr += 4) {
                if (i >= len) { gpu_error("method data past the segment", h); return; }
                uint32_t d = p[i++];
                if (addr == 0x0) {                        /* SET_OBJECT */
                    if (subch != 4 || d != CLASS_ENG) gpu_error("SET_OBJECT", d); else R.subch4_obj = d;
                } else if (addr >= 0x5c && addr <= 0x6c) {
                    if (subch != 0) gpu_error("host semaphore off subchannel 0", subch);
                    if (addr == 0x5c) R.sem_lo = d; else if (addr == 0x60) R.sem_hi = d;
                    else if (addr == 0x64) R.pay_lo = d; else if (addr == 0x68) R.pay_hi = d;
                    else {
                        if (d != 0x01100001u) gpu_error("SEM_EXECUTE (release, WFI, 64-bit, no timestamp)", d);
                        uint64_t *s = (uint64_t *) translate(((uint64_t) R.sem_hi << 32) | R.sem_lo, 8);
                        if (!s) { gpu_error("semaphore not mapped", R.sem_lo); return; }
                        *s = ((uint64_t) R.pay_hi << 32) | R.pay_lo; R.releases++;
                    }
                } else if (addr == 0x20) {                /* NON_STALL_INTERRUPT */
                    if (d != 0) gpu_error("NON_STALL_INTERRUPT data", d);
                    nonstall = 1; R.nonstall++;
                } else if (subch == 4 && R.subch4_obj == CLASS_ENG) {
                    if (addr == 0x400) R.ce_in_hi = d; else if (addr == 0x404) R.ce_in_lo = d;
                    else if (addr == 0x408) R.ce_out_hi = d; else if (addr == 0x40c) R.ce_out_lo = d;
                    else if (addr == 0x418) R.ce_len = d;
                    else if (addr == 0x410) R.ce_pin = d; else if (addr == 0x414) R.ce_pout = d;
                    else if (addr == 0x41c) R.ce_lines = d;
                    else if (addr == 0x300 && d == (0x04000186u | (1u << 9))) {   /* 0.6.43: MULTI_LINE_ENABLE, pitched */
                        uint64_t src = ((uint64_t) R.ce_in_hi << 32) | R.ce_in_lo, dst = ((uint64_t) R.ce_out_hi << 32) | R.ce_out_lo;
                        if (!R.ce_lines || R.ce_pin < R.ce_len || R.ce_pout < R.ce_len) { gpu_error("multi-line copy geometry", R.ce_lines); return; }
                        for (uint32_t l = 0; l < R.ce_lines; l++) {
                            unsigned char *s = translate(src + (uint64_t) l * R.ce_pin, R.ce_len), *t = translate(dst + (uint64_t) l * R.ce_pout, R.ce_len);
                            if (!s || !t) { gpu_error("CE multi-line copy outside a mapping", s ? dst : src); return; }
                            memmove(t, s, R.ce_len);
                        }
                        R.copied += (uint64_t) R.ce_len * R.ce_lines; R.launches++; R.multi++; has_launch = 1;
                    }
                    else if (addr == 0x704) R.remap_b = d;   /* P7: SET_REMAP_CONST_B, SET_REMAP_COMPONENTS */
                    else if (addr == 0x708) R.remap_comp = d;
                    else if (addr == 0x300 && d == 0x04000586u) {   /* P7: the same with REMAP_ENABLE: a fill */
                        if ((R.remap_comp & 0x7u) != 5u || (R.remap_comp >> 24) != 0u || (R.remap_comp & ~0x00030007u))
                            { gpu_error("SET_REMAP_COMPONENTS (DST_X = CONST_B, one component)", R.remap_comp); return; }
                        const uint32_t size = ((R.remap_comp >> 16) & 3u) + 1u;
                        if (size == 3u) { gpu_error("remap component size 3", R.remap_comp); return; }
                        uint64_t dst = ((uint64_t) R.ce_out_hi << 32) | R.ce_out_lo;
                        unsigned char *t = translate(dst, (uint64_t) R.ce_len * size);
                        if (!t) { gpu_error("CE fill outside a mapping", dst); return; }
                        for (uint32_t e = 0; e < R.ce_len; e++) memcpy(t + (uint64_t) e * size, &R.remap_b, size);
                        R.copied += (uint64_t) R.ce_len * size; R.launches++; R.fills++; has_launch = 1;
                    } else if (addr == 0x300) {
                        if (d != 0x04000186u) gpu_error("LAUNCH_DMA (non-pipelined, flush sys, pitch, virtual, no PLC)", d);
                        uint64_t src = ((uint64_t) R.ce_in_hi << 32) | R.ce_in_lo, dst = ((uint64_t) R.ce_out_hi << 32) | R.ce_out_lo;
                        unsigned char *s = translate(src, R.ce_len), *t = translate(dst, R.ce_len);
                        if (!s || !t) { gpu_error("CE copy outside a mapping", s ? dst : src); return; }
                        memmove(t, s, R.ce_len); R.copied += R.ce_len; R.launches++; has_launch = 1;
                    } else gpu_error("CE method", addr);
                } else gpu_error("method", addr | (subch << 16));
            }
        }
        if (has_launch && !R.nfirst) { R.nfirst = len < 32 ? len : 32; memcpy(R.first_words, p, R.nfirst * 4); }
    }
    if (nonstall && !R.no_callbacks && R.bound_channel == R.h_channel && R.bound_index == NV2080_NOTIFIERS_CE(2))
        fire(R.h_semsurf);
}

static int d_alloc_stack(nvidia_modeset_stack_ptr *sp) { *sp = (nvidia_modeset_stack_ptr) 0x5; return 0; }
static void d_free_stack(nvidia_modeset_stack_ptr sp) { (void) sp; }
static NvU32 d_enum(nv_gpu_info_t *g) { memset(g, 0, sizeof *g); g[0].gpu_id = GPU_ID; g[0].pci_info.bus = 0x2d; return 1; }
static int d_open(NvU32 id, nvidia_modeset_stack_ptr sp, NvBool r) { (void) sp; (void) r; return id == GPU_ID ? 0 : -1; }
static void d_close(NvU32 id, nvidia_modeset_stack_ptr sp, NvBool r) { (void) id; (void) sp; (void) r; }

static uint32_t d_alloc(NVOS64_PARAMETERS *a)
{
    if (a->hClass == NV01_ROOT) { *(NvHandle *) NvP64_VALUE(a->pAllocParms) = KCLIENT; add(KCLIENT, 0, NV01_ROOT); return NV_OK; }
    if (a->hRoot != KCLIENT) return NV_ERR_INVALID_CLIENT;
    if (a->hClass == R.fail_class) return R.fail_status;
    if (!obj(a->hObjectParent)) return NV_ERR_INVALID_OBJECT_PARENT;
    void *pp = NvP64_VALUE(a->pAllocParms);
    struct obj *o = add(a->hObjectNew, a->hObjectParent, a->hClass);
    if (!o) return NV_ERR_INSERT_DUPLICATE_NAME;
    switch (a->hClass) {
    case NV01_MEMORY_LOCAL_USER: case NV01_MEMORY_SYSTEM: {
        NV_MEMORY_ALLOCATION_PARAMS *p = pp;
        if (a->hClass == NV01_MEMORY_SYSTEM && p->size == R.fail_sys_bytes) { o->live = 0; return NV_ERR_NO_MEMORY; }
        o->bytes = p->size; o->mem = calloc(1, p->size); o->attr = p->attr; o->attr2 = p->attr2; o->flags = p->flags; o->type = p->type;
        if (a->hClass == NV01_MEMORY_LOCAL_USER && p->type == NVOS32_TYPE_DMA) { R.userd = *p; R.h_userd = o->h; }
        if (a->hClass == NV01_MEMORY_SYSTEM && !FLD_TEST_DRF(OS32, _ATTR, _LOCATION, _PCI, p->attr)) gpu_error("system memory not LOCATION_PCI", p->attr);
        if (a->hObjectParent != 0x4e4a0000u) gpu_error("memory not under the device", a->hObjectParent);
        return NV_OK;
    }
    case NV01_MEMORY_SYSTEM_OS_DESCRIPTOR: {   /* PA4: NVGA's page list (NVGRM's struct nvg_sgt); here SYS's pages, in order */
        NV_OS_DESC_MEMORY_ALLOCATION_PARAMS *p = pp;
        /* as osCreateOsDescriptorFromSgtPtr: the descriptor is {sgt, gem}, the list behind sgt */
        const NVOS32_DESCRIPTOR_TYPE_OS_SGT_PTR_PARAMETERS *sp = NvP64_VALUE(p->descriptor);
        const struct nvg_sgt *sg = sp ? NvP64_VALUE(sp->sgt) : NULL;
        if (p->descriptorType != NVOS32_DESCRIPTOR_TYPE_OS_SGT_PTR || !sp || sp->gem || !sg || sg->magic != NVG_SGT_MAGIC || !sg->phys ||
            (sg->page_count << 12) != p->limit + 1) { o->live = 0; gpu_error("os descriptor", p->descriptorType); return NV_ERR_INVALID_ARGUMENT; }
        for (uint64_t i = 1; i < sg->page_count; i++)
            if (sg->phys[i] != sg->phys[0] + (i << 12)) { o->live = 0; gpu_error("page list order", i); return NV_ERR_INVALID_ARGUMENT; }
        if (!FLD_TEST_DRF(OS32, _ATTR, _LOCATION, _PCI, p->attr)) gpu_error("os descriptor not LOCATION_PCI", p->attr);
        o->bytes = p->limit + 1; o->mem = (unsigned char *) (uintptr_t) sg->phys[0]; o->attr = p->attr;
        R.os_descs++;
        return NV_OK;
    }
    case NV01_MEMORY_VIRTUAL: R.vas = *(NV_MEMORY_VIRTUAL_ALLOCATION_PARAMS *) pp; R.h_vas = o->h; R.vas_parent = a->hObjectParent; return NV_OK;
    case NV50_MEMORY_VIRTUAL: {
        NV_MEMORY_ALLOCATION_PARAMS *p = pp;
        R.pbva = *p; R.h_pbva = o->h;
        if (p->alignment && (PB_RESERVE % p->alignment)) gpu_error("reservation alignment", p->alignment);
        p->offset = PB_RESERVE; o->va_offset = PB_RESERVE; o->va_size = p->size;
        return NV_OK;
    }
    case NV01_CONTEXT_DMA: R.ctxdma = *(NV_CONTEXT_DMA_ALLOCATION_PARAMS *) pp; R.h_ctxdma = o->h; return NV_OK;
    case HOPPER_USERMODE_A: case VOLTA_USERMODE_A:
        if (pp) R.um = *(NV_HOPPER_USERMODE_A_PARAMS *) pp;
        R.h_usermode = o->h; R.um_parent = a->hObjectParent; R.um_class = a->hClass;
        o->bytes = NVC361_NV_USERMODE__SIZE; o->mem = calloc(1, o->bytes); return NV_OK;
    case BLACKWELL_CHANNEL_GPFIFO_B:
        R.ch = *(NV_CHANNEL_ALLOC_PARAMS *) pp; R.ch_parent = a->hObjectParent; R.ch_class = a->hClass; R.h_channel = o->h;
        return NV_OK;
    case BLACKWELL_DMA_COPY_B:
        R.cep = *(NVB0B5_ALLOCATION_PARAMETERS *) pp; R.ce_parent = a->hObjectParent; R.h_ce = o->h; R.ce_class = a->hClass;
        return NV_OK;
    case NV_SEMAPHORE_SURFACE:
        R.ssp = *(NV_SEMAPHORE_SURFACE_ALLOC_PARAMETERS *) pp; R.h_semsurf = o->h; R.ss_parent = a->hObjectParent;
        o->sem_mem = R.ssp.hSemaphoreMem;
        if (R.ssp.hMaxSubmittedMem != 0) { o->live = 0; return NV_ERR_INVALID_PARAMETER; }   /* 64-bit (sem_surf.c) */
        return NV_OK;
    case NV01_DEVICE_0: case NV20_SUBDEVICE_0: return NV_OK;
    }
    o->live = 0;
    return NV_ERR_INVALID_CLASS;
}

static uint32_t d_control(NVOS54_PARAMETERS *c)
{
    void *pp = NvP64_VALUE(c->params);
    if (c->cmd == R.fail_cmd) return R.fail_status;
    switch (c->cmd) {
    case NV0000_CTRL_CMD_GPU_GET_ID_INFO_V2: ((NV0000_CTRL_GPU_GET_ID_INFO_V2_PARAMS *) pp)->deviceInstance = 0; return NV_OK;
    case NV2080_CTRL_CMD_FB_GET_SEMAPHORE_SURFACE_LAYOUT: {
        NV2080_CTRL_FB_GET_SEMAPHORE_SURFACE_LAYOUT_PARAMS *p = pp;
        p->size = R.sem_size; p->maxSubmittedSemaphoreValueOffset = 8; p->caps = R.sem_caps; return NV_OK;
    }
    case NV0080_CTRL_CMD_GPU_GET_CLASSLIST_V2: {
        NV0080_CTRL_GPU_GET_CLASSLIST_V2_PARAMS *p = pp;
        static const uint32_t cl[] = { NV01_MEMORY_SYSTEM, NV01_MEMORY_LOCAL_USER, NV01_MEMORY_VIRTUAL, NV50_MEMORY_VIRTUAL,
                                       NV01_CONTEXT_DMA, VOLTA_USERMODE_A, HOPPER_USERMODE_A, BLACKWELL_CHANNEL_GPFIFO_B,
                                       BLACKWELL_DMA_COPY_B, NV_SEMAPHORE_SURFACE };
        if (c->hObject != 0x4e4a0000u || c->paramsSize != sizeof *p) return NV_ERR_INVALID_ARGUMENT;
        p->numClasses = sizeof cl / sizeof cl[0]; memcpy(p->classList, cl, sizeof cl); return NV_OK;
    }
    case NV2080_CTRL_CMD_GPU_GET_ENGINES_V2: {
        NV2080_CTRL_GPU_GET_ENGINES_V2_PARAMS *p = pp;
        if (c->hObject != 0x4e4a8000u) return NV_ERR_INVALID_ARGUMENT;
        p->engineCount = 4; p->engineList[0] = NV2080_ENGINE_TYPE_GRAPHICS; p->engineList[1] = NV2080_ENGINE_TYPE_COPY(0);
        p->engineList[2] = NV2080_ENGINE_TYPE_COPY(1); p->engineList[3] = NV2080_ENGINE_TYPE_COPY(2); return NV_OK;
    }
    case NV2080_CTRL_CMD_CE_GET_CAPS_V2: {
        NV2080_CTRL_CE_GET_CAPS_V2_PARAMS *p = pp;   /* CE0 the graphics CE, CE1 no system memory, CE2 both ways */
        memset(p->capsTbl, 0, sizeof p->capsTbl);
        if (p->ceEngineType == NV2080_ENGINE_TYPE_COPY(0)) p->capsTbl[0] = 0x01 | 0x04 | 0x08;
        else if (p->ceEngineType == NV2080_ENGINE_TYPE_COPY(2)) p->capsTbl[0] = 0x04 | 0x08;
        return NV_OK;
    }
    case NV2080_CTRL_CMD_BUS_GET_INFO: {
        NV2080_CTRL_BUS_GET_INFO_PARAMS *p = pp;
        NV2080_CTRL_BUS_INFO *l = NvP64_VALUE(p->busInfoList);
        if (p->busInfoListSize != 1 || l[0].index != NV2080_CTRL_BUS_INFO_INDEX_COHERENT_DMA_FLAGS) return NV_ERR_INVALID_ARGUMENT;
        l[0].data = R.coherent ? DRF_DEF(2080_CTRL_BUS_INFO, _COHERENT_DMA_FLAGS, _GPUGART, _TRUE) : 0; return NV_OK;
    }
    case NVA06F_CTRL_CMD_BIND:
        if (c->hObject != R.h_channel) return NV_ERR_INVALID_OBJECT;
        R.bind_engine = ((NVA06F_CTRL_BIND_PARAMS *) pp)->engineType; return NV_OK;
    case NVA06F_CTRL_CMD_GPFIFO_SCHEDULE:
        if (c->hObject != R.h_channel || !R.bind_engine) return NV_ERR_INVALID_STATE;
        R.scheduled = ((NVA06F_CTRL_GPFIFO_SCHEDULE_PARAMS *) pp)->bEnable; return NV_OK;
    case NVC36F_CTRL_CMD_GPFIFO_SET_WORK_SUBMIT_TOKEN_NOTIF_INDEX:
        R.token_index = ((NVC36F_CTRL_GPFIFO_SET_WORK_SUBMIT_TOKEN_NOTIF_INDEX_PARAMS *) pp)->index; return NV_OK;
    case NVC36F_CTRL_CMD_GPFIFO_GET_WORK_SUBMIT_TOKEN: {
        struct obj *n = obj(R.ctxdma.hMemory);
        if (!n || c->hObject != R.h_channel) return NV_ERR_INVALID_STATE;
        ((NvNotification *) n->mem)[R.token_index].info32 = TOKEN;    /* through the error context DMA */
        ((NVC36F_CTRL_CMD_GPFIFO_GET_WORK_SUBMIT_TOKEN_PARAMS *) pp)->workSubmitToken = TOKEN; return NV_OK;
    }
    case NV906F_CTRL_GET_CLASS_ENGINEID: {
        NV906F_CTRL_GET_CLASS_ENGINEID_PARAMS *p = pp;
        R.ceid_queries++;
        if (c->hObject != R.h_channel || p->hObject != R.h_ce) return NV_ERR_INVALID_OBJECT;
        p->classEngineID = CLASS_ENG; p->classID = R.ce_class; return NV_OK;
    }
    case NV_SEMAPHORE_SURFACE_CTRL_CMD_BIND_CHANNEL: {
        NV_SEMAPHORE_SURFACE_CTRL_BIND_CHANNEL_PARAMS *p = pp;
        if (c->hObject != R.h_semsurf || p->numNotifyIndices != 1) return NV_ERR_INVALID_ARGUMENT;
        R.bound_channel = p->hChannel; R.bound_index = p->notifyIndices[0]; return NV_OK;
    }
    case NV_SEMAPHORE_SURFACE_CTRL_CMD_UNBIND_CHANNEL:
        if (((NV_SEMAPHORE_SURFACE_CTRL_UNBIND_CHANNEL_PARAMS *) pp)->hChannel == R.bound_channel) R.unbound++, R.bound_channel = 0;
        return NV_OK;
    case NV_SEMAPHORE_SURFACE_CTRL_CMD_REF_MEMORY: {
        NV_SEMAPHORE_SURFACE_CTRL_REF_MEMORY_PARAMS *p = pp;
        struct obj *s = obj(c->hObject);
        if (!s || s->cls != NV_SEMAPHORE_SURFACE) return NV_ERR_INVALID_OBJECT;
        /* the writer's memory duplicated under NVGA's device */
        struct obj *m = add(0x5e000000u | (c->hObject & 0xffff), 0x4e4a0000u, NV01_MEMORY_SYSTEM);
        m->bytes = 8192; m->mem = calloc(1, 8192); s->sem_mem = m->h; R.writer_mem = m->h;
        p->hSemaphoreMem = m->h; p->hMaxSubmittedMem = 0; return NV_OK;
    }
    case NV_SEMAPHORE_SURFACE_CTRL_CMD_REGISTER_WAITER: {
        NV_SEMAPHORE_SURFACE_CTRL_REGISTER_WAITER_PARAMS *p = pp;
        struct obj *s = obj(c->hObject);
        if (!s || s->cls != NV_SEMAPHORE_SURFACE || !p->notificationHandle || p->newValue) return NV_ERR_INVALID_ARGUMENT;
        R.registers++;
        if (sem_value(c->hObject, p->index) >= p->waitValue) { R.already++; return NV_ERR_ALREADY_SIGNALLED; }
        for (unsigned i = 0; i < 64; i++)
            if (R.w[i].live && R.w[i].surf == c->hObject && R.w[i].index == p->index && R.w[i].value == p->waitValue &&
                (uintptr_t) R.w[i].cb == p->notificationHandle) return NV_ERR_STATE_IN_USE;
        for (unsigned i = 0; i < 64; i++)
            if (!R.w[i].live) {
                R.w[i] = (struct waiter) { 1, c->hObject, p->index, p->waitValue, (void *) (uintptr_t) p->notificationHandle };
                return NV_OK;
            }
        return NV_ERR_NO_MEMORY;
    }
    case NV_SEMAPHORE_SURFACE_CTRL_CMD_UNREGISTER_WAITER: {
        NV_SEMAPHORE_SURFACE_CTRL_UNREGISTER_WAITER_PARAMS *p = pp;
        R.unregisters++;
        for (unsigned i = 0; i < 64; i++)
            if (R.w[i].live && R.w[i].surf == c->hObject && R.w[i].index == p->index && R.w[i].value == p->waitValue &&
                (uintptr_t) R.w[i].cb == p->notificationHandle) {
                if (R.fail_unregister_once) {           /* the RM already took it for delivery: in flight */
                    R.fail_unregister_once = 0; return NV_ERR_GENERIC;
                }
                R.w[i].live = 0; return NV_OK;
            }
        return NV_ERR_GENERIC;
    }
    case NV_SEMAPHORE_SURFACE_CTRL_CMD_SET_VALUE: {
        NV_SEMAPHORE_SURFACE_CTRL_SET_VALUE_PARAMS *p = pp;
        struct obj *s = obj(c->hObject), *m = s ? obj(s->sem_mem) : 0;
        if (!m) return NV_ERR_INVALID_OBJECT;
        *(uint64_t *) (m->mem + p->index * R.sem_size) = p->newValue;
        fire(c->hObject);                                 /* in the caller's thread, as _semsurfSetValueAndNotify */
        return NV_OK;
    }
    }
    return NV_ERR_NOT_SUPPORTED;
}

static void d_op(nvidia_modeset_stack_ptr sp, void *cmd)
{
    (void) sp;
    nvidia_kernel_rmapi_ops_t *o = cmd;
    switch (o->op) {
    case NV04_ALLOC: o->params.alloc.status = d_alloc(&o->params.alloc); return;
    case NV01_FREE:
        if (!obj(o->params.free.hObjectOld)) { o->params.free.status = NV_ERR_INVALID_OBJECT; return; }
        if (obj(o->params.free.hObjectOld)->parent != o->params.free.hObjectParent && o->params.free.hObjectOld != KCLIENT)
            gpu_error("free under the wrong parent", o->params.free.hObjectOld);
        kill(o->params.free.hObjectOld); o->params.free.status = NV_OK; return;
    case NV04_CONTROL: o->params.control.status = d_control(&o->params.control); return;
    case NV04_DUP_OBJECT: {
        NVOS55_PARAMETERS *d = &o->params.dupObject;
        if (d->hClientSrc != WRITER_CLIENT || d->hObjectSrc != WRITER_SURF) { d->status = NV_ERR_INVALID_OBJECT; return; }
        add(d->hObject, d->hParent, NV_SEMAPHORE_SURFACE); d->status = NV_OK; return;
    }
    case NV04_MAP_MEMORY: {
        NVOS33_PARAMETERS *m = &o->params.mapMemory;
        struct obj *x = obj(m->hMemory);
        if (!x || !x->mem || m->offset + m->length > x->bytes) { m->status = NV_ERR_INVALID_LIMIT; return; }
        if (m->hDevice != 0x4e4a0000u && m->hDevice != 0x4e4a8000u) { m->status = NV_ERR_INVALID_OBJECT_PARENT; return; }
        if ((x->cls == HOPPER_USERMODE_A || x->h == R.h_userd) && m->hDevice != 0x4e4a8000u) gpu_error("usermode/USERD map not on the subdevice", x->h);
        R.cpu_maps++; m->pLinearAddress = NV_PTR_TO_NvP64(x->mem + m->offset); m->status = NV_OK; return;
    }
    case NV04_UNMAP_MEMORY: R.cpu_unmaps++; o->params.unmapMemory.status = NV_OK; return;
    case NV04_MAP_MEMORY_DMA: {
        NVOS46_PARAMETERS *m = &o->params.mapMemoryDma;
        struct obj *x = obj(m->hMemory), *d = obj(m->hDma);
        if (!x || !d || !x->mem || m->offset || m->length > x->bytes || m->hDevice != 0x4e4a0000u) { m->status = NV_ERR_INVALID_ARGUMENT; return; }
        uint64_t va;
        if (d->cls == NV50_MEMORY_VIRTUAL) { if (m->length > d->va_size) { m->status = NV_ERR_INVALID_LIMIT; return; } va = d->va_offset; }
        else if (d->cls == NV01_MEMORY_VIRTUAL) { va = R.next_va; R.next_va += (m->length + 0xffff) & ~0xffffull; }
        else { m->status = NV_ERR_INVALID_OBJECT; return; }
        if (x->cls == NV01_MEMORY_SYSTEM || x->cls == NV01_MEMORY_SYSTEM_OS_DESCRIPTOR) {
            int wc = FLD_TEST_DRF(OS32, _ATTR, _COHERENCY, _WRITE_COMBINE, x->attr);
            if (wc != FLD_TEST_DRF(OS46, _FLAGS, _CACHE_SNOOP, _DISABLE, m->flags)) gpu_error("snoop flag for the coherency", m->flags);
        }
        for (unsigned i = 0; i < MAXMAP; i++)
            if (!R.m[i].live) {
                R.m[i] = (struct map) { 1, m->hDma, m->hMemory, m->flags, va, m->length, x->mem };
                R.gpu_maps++; m->dmaOffset = va; m->status = NV_OK; return;
            }
        m->status = NV_ERR_NO_MEMORY; return;
    }
    case NV04_UNMAP_MEMORY_DMA: {
        NVOS47_PARAMETERS *m = &o->params.unmapMemoryDma;
        for (unsigned i = 0; i < MAXMAP; i++)
            if (R.m[i].live && R.m[i].h_dma == m->hDma && R.m[i].h_mem == m->hMemory && R.m[i].va == m->dmaOffset) {
                R.m[i].live = 0; R.gpu_unmaps++; m->status = NV_OK; return;
            }
        m->status = NV_ERR_INVALID_ARGUMENT; return;
    }
    }
    gpu_error("unexpected RM op", o->op);
}
static unsigned d_get_rm_ops(void *p)
{
    nvidia_modeset_rm_ops_t *o = p;
    if (strcmp(o->version_string, NVGA_RM_VERSION)) return NV_ERR_GENERIC;
    o->alloc_stack = d_alloc_stack; o->free_stack = d_free_stack; o->enumerate_gpus = d_enum;
    o->open_gpu = d_open; o->close_gpu = d_close; o->op = d_op;
    return NV_OK;
}
static int d_client_owner(unsigned h, int *conn, void **task, unsigned *pid) { (void) h; (void) conn; (void) task; (void) pid; return -2; }
static int d_conn_owner(int c, void **task, unsigned *pid) { (void) c; (void) task; (void) pid; return -2; }

static const char *last_error;
static void gpu_error(const char *what, uint64_t a)
{
    R.gpu_errors++;
    if (!last_error) { last_error = what; fprintf(stderr, "double: %s (0x%llx)\n", what, (unsigned long long) a); }
}

/* ---- the kext side ---- */
static unsigned char SYS[48 << 20];
static unsigned sys_calls;
static int pm_depth, pm_copy_check, pm_copy_outside;
static uint32_t s_copy(void *ctx, uint64_t cookie, uint64_t off, volatile void *va, uint64_t n, int to_vram)
{
    if (pm_copy_check && pm_depth != 1) pm_copy_outside++;
    (void) ctx; (void) cookie; sys_calls++;
    if (to_vram) memcpy((void *) va, SYS + off, n); else memcpy(SYS + off, (const void *) va, n);
    return 0;
}
static void s_log(void *ctx, const char *what, uint64_t a, uint64_t b) { (void) ctx; (void) what; (void) a; (void) b; }
static uint64_t s_now(void *ctx) { (void) ctx; return R.clock; }
static void s_wake(void *ctx, volatile uint32_t *gen) { (void) ctx; (void) gen; R.wakes++; }
/* Sleeping is when the GPU (and the writer of the hold tests) gets to run. */
static unsigned suspend_in_wait;   /* a suspend begins during the next wait */
static void s_suspend_step(void);
static void s_sleep(void *ctx, volatile uint32_t *gen, uint32_t seen, uint64_t ns)
{
    s_suspend_step();
    (void) ctx;
    R.sleeps++;
    gpu_step();
    if (R.writer_target && R.writer_after && --R.writer_after == 0) {
        struct obj *m = obj(R.writer_mem);
        *(uint64_t *) (m->mem + 3 * R.sem_size) = R.writer_target;
        if (!R.no_callbacks) for (unsigned i = 0; i < R.nobj; i++) if (R.o[i].live && R.o[i].sem_mem == R.writer_mem) fire(R.o[i].h);
    }
    R.clock += *gen != seen ? 1000 : ns;
}

/* NVGRM's sleep gate (nvg_rm_ptrs.h): not recursive; `asleep_ends` wakes the GPU as the gate lets the caller in */
static int pm_max, pm_takes, asleep_ends, pm_refuse;
static unsigned pm_epochs;
static int d_pm_enter(unsigned ms) { (void) ms; pm_takes++; if (pm_refuse) { pm_refuse--; return 0; } if (++pm_depth > pm_max) pm_max = pm_depth;
                                     if (asleep_ends) { asleep_ends = 0; R.hang = 0; } return 1; }
static void d_pm_leave(void) { pm_depth--; }
static unsigned d_pm_epoch(void) { return pm_epochs; }
static struct nvg_rm_ptrs PTRS = { .abi = NVG_RM_PTRS_ABI, .size = sizeof(struct nvg_rm_ptrs), .version = NVGA_RM_VERSION,
                                   .get_rm_ops = d_get_rm_ops, .client_owner = d_client_owner, .conn_owner = d_conn_owner,
                                   .pm_enter = d_pm_enter, .pm_leave = d_pm_leave, .pm_epoch = d_pm_epoch };
/* A1: the copy engine's lock, recursive; depth back to 0 after every entry, and taken at all */
static int lock_depth, lock_max, lock_takes;
static void s_lock(void *c) { (void)c; lock_takes++; if (++lock_depth > lock_max) lock_max = lock_depth; }
static void s_unlock(void *c) { (void)c; lock_depth--; }
static struct nvga_rm_sys SYSI = { 0, s_copy, s_log, s_now, s_wake, s_sleep, s_lock, s_unlock, 0, 0, 0, 0 };
static struct nvga_rm RM;
static struct nvga_backend BE;
/* PA4: SYS as the plane's wired pages */
static unsigned host_wires, host_unwires, host_lists, host_fail;
static uint32_t s_host_pages(void *c, uint64_t cookie, const uint64_t **phys, uint64_t *n, uint32_t *off)
{
    (void) c;
    if (cookie != 0x5000 || host_fail) return 1;
    const uintptr_t base = (uintptr_t) SYS, lead = base & 0xfff;
    const uint64_t pages = (lead + sizeof SYS + 0xfff) >> 12;
    uint64_t *a = malloc(pages * sizeof *a);
    for (uint64_t i = 0; i < pages; i++) a[i] = (base & ~(uintptr_t) 0xfff) + (i << 12);
    host_wires++; host_lists++;
    *phys = a; *n = pages; *off = (uint32_t) lead;
    return 0;
}
static void s_host_done(void *c, const uint64_t *phys, uint64_t n) { (void) c; (void) n; host_lists--; free((void *) phys); }
static void s_host_unwire(void *c, uint64_t cookie) { (void) c; CHECK(cookie == 0x5000); host_unwires++; }
static unsigned host_keeps;
static void s_host_keep(void *c, uint64_t cookie) { (void) c; CHECK(cookie == 0x5000); host_keeps++; }
static struct nvga_rm_sys SYSH = { 0, s_copy, s_log, s_now, s_wake, s_sleep, s_lock, s_unlock, s_host_pages, s_host_done, s_host_unwire, s_host_keep };

static void open_rm(void)
{
    last_error = 0;
    CHECK(nvga_rm_open(&RM, &PTRS, 0, 0x2d, 0, 0, &SYSI) == NV_OK);
    nvga_rm_backend(&RM, &BE);
}
static uint32_t vram(uint64_t bytes) { uint32_t h = 0; uint64_t got = 0; CHECK(BE.vram_alloc(BE.ctx, bytes, NVGA_LAYOUT_PITCH, &h, &got) == NV_OK); return h; }
static void pattern(uint64_t n, unsigned seed) { for (uint64_t i = 0; i < n; i++) SYS[i] = (unsigned char) (i * 31 + seed + (i >> 13)); }
static int same_as_pattern(uint64_t n, unsigned seed) { for (uint64_t i = 0; i < n; i++) if (SYS[i] != (unsigned char) (i * 31 + seed + (i >> 13))) return 0; return 1; }

static void test_bringup(void)
{
    reset(); open_rm();
    unsigned before = live_objects();
    CHECK(nvga_ce_start(&RM) == NV_OK && RM.ce.state == NVGA_CE_READY);
    CHECK(R.gpu_errors == 0);
    /* classes and engine: Blackwell B host and CE, Hopper usermode; CE2, the one CE that is not the graphics CE and
       reads and writes system memory */
    CHECK(RM.ce.host_class == BLACKWELL_CHANNEL_GPFIFO_B && RM.ce.ce_class == BLACKWELL_DMA_COPY_B);
    CHECK(R.um_class == HOPPER_USERMODE_A && R.um_parent == RM.h_subdevice && R.um.bBar1Mapping == NV_TRUE && R.um.bPriv == NV_FALSE);
    CHECK(RM.ce.engine == NV2080_ENGINE_TYPE_COPY(2) && RM.ce.ce_index == 2);
    /* the default VA space, as NVKMS */
    CHECK(R.vas_parent == RM.h_device && R.vas.offset == 0 && R.vas.limit == 0 && R.vas.hVASpace == 0);
    /* the error context DMA over the notifiers: kernel mapping, no hash table, 11 notifiers */
    CHECK(R.ctxdma.hMemory == RM.ce.notif.h && R.ctxdma.offset == 0 && R.ctxdma.limit == 11 * 16 - 1);
    CHECK(R.ctxdma.flags == (DRF_DEF(OS03, _FLAGS, _MAPPING, _KERNEL) | DRF_DEF(OS03, _FLAGS, _HASH_TABLE, _DISABLE)));
    /* the pushbuffer: a naturally aligned virtual reservation, write-combined system memory mapped there */
    CHECK(R.pbva.flags == (NVOS32_ALLOC_FLAGS_MEMORY_HANDLE_PROVIDED | NVOS32_ALLOC_FLAGS_VIRTUAL | NVOS32_ALLOC_FLAGS_ALIGNMENT_FORCE));
    CHECK(R.pbva.size == NVGA_CE_PB_BYTES + NVGA_CE_GP_ENTRIES * 8 && R.pbva.alignment == 0x20000 && R.pbva.hVASpace == 0);
    CHECK(RM.ce.pb.gpu == PB_RESERVE && FLD_TEST_DRF(OS32, _ATTR, _COHERENCY, _WRITE_COMBINE, obj(RM.ce.pb.h)->attr));
    /* USERD: video memory, 4 KiB pages, uncached, forced alignment to its size, persistent */
    CHECK(R.userd.size == sizeof(BlackwellBControlGPFifo) && R.userd.alignment == sizeof(BlackwellBControlGPFifo));
    CHECK(R.userd.flags == (NVOS32_ALLOC_FLAGS_ALIGNMENT_FORCE | NVOS32_ALLOC_FLAGS_PERSISTENT_VIDMEM));
    CHECK(R.userd.attr == (DRF_DEF(OS32, _ATTR, _LOCATION, _VIDMEM) | DRF_DEF(OS32, _ATTR, _PAGE_SIZE, _4KB) | DRF_DEF(OS32, _ATTR, _COHERENCY, _UNCACHED)));
    /* the channel: exactly nvidia-push's parameters */
    CHECK(R.ch_parent == RM.h_device && R.ch_class == BLACKWELL_CHANNEL_GPFIFO_B);
    CHECK(R.ch.hObjectError == R.h_ctxdma && R.ch.hObjectBuffer == R.h_vas && R.ch.hVASpace == 0);
    CHECK(R.ch.gpFifoOffset == PB_RESERVE + NVGA_CE_PB_BYTES && R.ch.gpFifoEntries == NVGA_CE_GP_ENTRIES && R.ch.flags == 0);
    CHECK(R.ch.hUserdMemory[0] == R.h_userd && R.ch.hUserdMemory[1] == 0 && R.ch.userdOffset[0] == 0);
    CHECK(R.ch.engineType == NV2080_ENGINE_TYPE_COPY(2) && R.ch.hContextShare == 0 && R.ch.subDeviceId == 0);
    CHECK(R.bind_engine == NV2080_ENGINE_TYPE_COPY(2) && R.scheduled == NV_TRUE);
    CHECK(R.token_index == NV_CHANNELGPFIFO_NOTIFICATION_TYPE__SIZE_1);
    /* the CE object under the channel, and its SET_OBJECT value */
    CHECK(R.ce_parent == R.h_channel && R.ce_class == BLACKWELL_DMA_COPY_B);
    CHECK(R.cep.version == NVB0B5_ALLOCATION_PARAMETERS_VERSION_1 && R.cep.engineType == NV2080_ENGINE_TYPE_COPY(2));
    CHECK(RM.ce.class_engine_id == CLASS_ENG && R.subch4_obj == CLASS_ENG);
    /* the timeline surface: 64-bit (no max-submitted memory), bound on CE2's nonstall notifier */
    CHECK(R.ss_parent == RM.h_subdevice && R.ssp.hSemaphoreMem == RM.ce.sem.h && R.ssp.hMaxSubmittedMem == 0 && R.ssp.flags == 0);
    CHECK(RM.ce.bound && R.bound_channel == R.h_channel && R.bound_index == NV2080_NOTIFIERS_CE(2));
    /* staging: two 8 MiB cached buffers, GPU-mapped with snooping */
    CHECK(RM.ce.stage_bytes == NVGA_CE_STAGE_MAX && RM.ce.stage[0].gpu && RM.ce.stage[1].gpu);
    CHECK(FLD_TEST_DRF(OS32, _ATTR, _COHERENCY, _CACHED, obj(RM.ce.stage[0].h)->attr));
    /* the first push: PB_EXTENDED_BASE, SET_OBJECT, timeline 1; waited for by callback */
    CHECK(R.ext_base == 1 && R.kicks_seen == 1 && R.releases == 1 && R.nonstall == 1);
    CHECK(*(uint64_t *) obj(RM.ce.sem.h)->mem == 1 && RM.ce.submitted == 1);
    CHECK(R.callbacks == 1 && RM.ce.st.wake_callback == 1 && RM.ce.st.wake_poll == 0 && R.wakes == 1);
    CHECK(nvga_ce_start(&RM) == NV_OK);                /* idempotent */
    /* the callback self-test: a waiter on index 1, SET_VALUE from the CPU */
    uint64_t ns = 0;
    unsigned cb = R.callbacks;
    CHECK(nvga_ce_test_callback(&RM, &ns) == NV_OK && R.callbacks == cb + 1);
    CHECK(*(uint64_t *) (obj(RM.ce.sem.h)->mem + R.sem_size) == 1);
    for (unsigned i = 0; i < NVGA_RM_WAITERS; i++) CHECK(RM.waiter[i].state == 0);
    /* close: unbinds, frees everything it made (the client goes last) */
    unsigned objects = live_objects();
    CHECK(objects > before);
    nvga_rm_close(&RM);
    CHECK(R.unbound == 1 && R.gpu_errors == 0);
    CHECK(R.cpu_maps == R.cpu_unmaps && R.gpu_maps == R.gpu_unmaps);
}

static void test_copies(void)
{
    reset(); open_rm();
    const uint64_t n = (20u << 20) + 0x10000;     /* three chunks: 8 + 8 + 4 MiB + 64 KiB */
    uint32_t h = vram(n);
    /* page-on through the copy engine, page-off through BAR1: the data made it into video memory */
    pattern(n, 5);
    CHECK(BE.copy(BE.ctx, h, 0x5000, n, 1) == NV_OK);
    CHECK(RM.ce.state == NVGA_CE_READY && RM.ce.st.ce_copies == 1 && R.launches == 3 && R.copied == n);
    CHECK(memcmp(obj(h)->mem, SYS, n) == 0);
    memset(SYS, 0, n);
    nvga_ce_set_mode(&RM, NVGA_COPY_BAR1);
    unsigned launches = R.launches;
    CHECK(BE.copy(BE.ctx, h, 0x5000, n, 0) == NV_OK && R.launches == launches && RM.ce.st.bar1_copies == 1);
    CHECK(same_as_pattern(n, 5));
    /* page-off through the copy engine: pipelined, chunk k+1 in flight while chunk k is copied out */
    nvga_ce_set_mode(&RM, NVGA_COPY_AUTO);
    memset(SYS, 0, n);
    sys_calls = 0;
    CHECK(BE.copy(BE.ctx, h, 0x5000, n, 0) == NV_OK && sys_calls == 3 && R.launches == launches + 3);
    CHECK(same_as_pattern(n, 5));
    /* the words of the first copy push, as on the card (native/blackwell_packet.h header encoding) */
    const uint64_t src = RM.ce.stage[0].gpu, dst = RM.mem[0].gpu_va;
    const uint32_t want[] = { 0x20048100u, (uint32_t) (src >> 32), (uint32_t) src, (uint32_t) (dst >> 32), (uint32_t) dst,
                              0x20018106u, 8u << 20, 0x200180c0u, 0x04000186u,
                              0x20050017u, (uint32_t) RM.ce.sem.gpu, (uint32_t) (RM.ce.sem.gpu >> 32), 2, 0, 0x01100001u,
                              0x20010008u, 0 };
    CHECK(R.nfirst == 17 && memcmp(R.first_words, want, sizeof want) == 0);
    /* the video memory is mapped once, and unmapped before it is freed */
    CHECK(RM.mem[0].handle == h && RM.mem[0].gpu_va);
    unsigned gum = R.gpu_unmaps;
    BE.vram_free(BE.ctx, h);
    CHECK(R.gpu_unmaps == gum + 1 && !obj(h));
    /* a copy into a different, small memory: one chunk; every push rang the doorbell */
    uint32_t h2 = vram(0x10000);
    pattern(0x10000, 9);
    CHECK(BE.copy(BE.ctx, h2, 0, 0x10000, 1) == NV_OK && memcmp(obj(h2)->mem, SYS, 0x10000) == 0);
    CHECK(R.kicks_seen >= 1 && RM.ce.st.timeouts == 0 && R.gpu_errors == 0);
    CHECK(RM.ce.st.wake_poll == 0 && RM.ce.st.wake_callback >= 3);
    nvga_rm_close(&RM);
    CHECK(R.cpu_maps == R.cpu_unmaps && R.gpu_maps == R.gpu_unmaps && R.gpu_errors == 0);
}

static void test_wrap(void)
{
    /* 1500 small copies: the GPFIFO (512) and the ring wrap; NVGA drains before reusing them */
    reset(); open_rm();
    uint32_t h = vram(0x10000);
    for (unsigned i = 0; i < 1500; i++) {
        pattern(0x1000, i);
        CHECK(BE.copy(BE.ctx, h, 0, 0x1000, 1) == NV_OK);
        memset(SYS, 0, 0x1000);
        CHECK(BE.copy(BE.ctx, h, 0, 0x1000, 0) == NV_OK);
        if (!same_as_pattern(0x1000, i)) { CHECK(0); break; }
    }
    CHECK(RM.ce.st.drains >= 5 && RM.ce.submitted == 3001 && R.gpu_errors == 0 && RM.ce.state == NVGA_CE_READY);
    nvga_rm_close(&RM);
}

static void test_polling(void)
{
    /* nonstall interrupts that never reach NVGA: the waits still end, by polling */
    reset(); R.no_callbacks = 1; open_rm();
    uint32_t h = vram(0x100000);
    pattern(0x100000, 3);
    CHECK(BE.copy(BE.ctx, h, 0, 0x100000, 1) == NV_OK && memcmp(obj(h)->mem, SYS, 0x100000) == 0);
    CHECK(RM.ce.st.wake_callback == 0 && RM.ce.st.wake_poll == 2 && R.callbacks == 0);
    for (unsigned i = 0; i < NVGA_RM_WAITERS; i++) CHECK(RM.waiter[i].state == 0);   /* unregistered */
    CHECK(R.unregisters == 2);
    nvga_rm_close(&RM);

    /* no 64-bit semaphore surfaces: no surface, no waiters, 100 us polling */
    reset(); R.sem_caps = 0; open_rm();
    h = vram(0x100000);
    CHECK(BE.copy(BE.ctx, h, 0, 0x100000, 1) == NV_OK && RM.ce.bound == 0 && R.h_semsurf == 0 && R.registers == 0);
    CHECK(RM.ce.st.wake_poll == 2);
    nvga_rm_close(&RM);
    CHECK(R.gpu_errors == 0);
}

static void test_broken(void)
{
    /* the GPU stops: the wait times out (2 s), the channel is marked broken, BAR1 redoes the copy, and stays */
    reset(); open_rm();
    const uint64_t n = 12u << 20;
    uint32_t h = vram(n);
    CHECK(nvga_ce_start(&RM) == NV_OK);
    R.hang = 1;
    pattern(n, 11);
    const uint64_t t0 = R.clock;
    CHECK(BE.copy(BE.ctx, h, 0, n, 1) == NV_OK);
    CHECK(RM.ce.state == NVGA_CE_BROKEN && RM.ce.st.timeouts == 1 && R.clock - t0 >= NVGA_CE_WAIT_NS);
    CHECK(memcmp(obj(h)->mem, SYS, n) == 0 && RM.ce.st.bar1_copies == 1);
    unsigned submits = RM.ce.st.submits;
    memset(SYS, 0, n);
    CHECK(BE.copy(BE.ctx, h, 0, n, 0) == NV_OK && same_as_pattern(n, 11) && RM.ce.st.submits == submits);
    /* forced copy-engine mode: the error, no BAR1 */
    nvga_ce_set_mode(&RM, NVGA_COPY_CE);
    CHECK(BE.copy(BE.ctx, h, 0, n, 0) == NV_ERR_TIMEOUT);
    /* close leaves the broken channel, its staging and its mappings to the client free */
    unsigned freed_before = R.gpu_unmaps;
    nvga_rm_close(&RM);
    CHECK(R.gpu_unmaps == freed_before && R.unbound == 0 && !obj(KCLIENT));

    /* a channel error written into the error notifier: broken at once, no 2 s wait, BAR1 */
    reset(); open_rm();
    h = vram(0x10000);
    CHECK(nvga_ce_start(&RM) == NV_OK);
    R.raise_error = 1;
    pattern(0x10000, 2);
    const uint64_t t1 = R.clock;
    CHECK(BE.copy(BE.ctx, h, 0, 0x10000, 1) == NV_OK && memcmp(obj(h)->mem, SYS, 0x10000) == 0);
    CHECK(RM.ce.state == NVGA_CE_BROKEN && RM.ce.init_status == 0x1f && RM.ce.st.timeouts == 0 && R.clock - t1 < 10000000ull);
    nvga_rm_close(&RM);
    /* the same during bring-up: the first push never lands */
    reset(); R.raise_error = 1; open_rm();
    CHECK(nvga_ce_start(&RM) == 0x1f && RM.ce.state == NVGA_CE_BROKEN && RM.ce.init_step == 22);   /* S_FIRST_PUSH */
    nvga_rm_close(&RM);
}

static void test_unavailable(void)
{
    /* every bring-up step that fails leaves nothing behind and BAR1 doing the copy */
    static const uint32_t classes[] = { NV01_MEMORY_VIRTUAL, HOPPER_USERMODE_A, NV01_CONTEXT_DMA, NV50_MEMORY_VIRTUAL,
                                        BLACKWELL_CHANNEL_GPFIFO_B, BLACKWELL_DMA_COPY_B, NV01_MEMORY_LOCAL_USER };
    static const uint32_t cmds[] = { NV0080_CTRL_CMD_GPU_GET_CLASSLIST_V2, NV2080_CTRL_CMD_GPU_GET_ENGINES_V2,
                                     NV2080_CTRL_CMD_BUS_GET_INFO, NVA06F_CTRL_CMD_BIND, NVA06F_CTRL_CMD_GPFIFO_SCHEDULE,
                                     NVC36F_CTRL_CMD_GPFIFO_SET_WORK_SUBMIT_TOKEN_NOTIF_INDEX,
                                     NVC36F_CTRL_CMD_GPFIFO_GET_WORK_SUBMIT_TOKEN, NV906F_CTRL_GET_CLASS_ENGINEID };
    for (unsigned i = 0; i < sizeof classes / sizeof classes[0] + sizeof cmds / sizeof cmds[0]; i++) {
        reset(); open_rm();
        uint32_t h = vram(0x10000);
        unsigned objects = live_objects();
        if (i < sizeof classes / sizeof classes[0]) R.fail_class = classes[i];
        else R.fail_cmd = cmds[i - sizeof classes / sizeof classes[0]];
        if (R.fail_class == NV01_MEMORY_LOCAL_USER) R.fail_status = NV_ERR_NO_MEMORY;
        CHECK(nvga_ce_start(&RM) == NV_ERR_NO_MEMORY && RM.ce.state == NVGA_CE_UNAVAILABLE && RM.ce.init_step);
        CHECK(live_objects() == objects && live_maps() == 0 && R.cpu_maps == R.cpu_unmaps);
        pattern(0x10000, i);
        CHECK(BE.copy(BE.ctx, h, 0, 0x10000, 1) == NV_OK && memcmp(obj(h)->mem, SYS, 0x10000) == 0);
        CHECK(RM.ce.st.bar1_copies == 1 && R.launches == 0);
        nvga_ce_set_mode(&RM, NVGA_COPY_CE);
        CHECK(BE.copy(BE.ctx, h, 0, 0x10000, 1) == NV_ERR_NO_MEMORY);
        nvga_rm_close(&RM);
        CHECK(R.gpu_errors == 0);
    }
    /* the semaphore surface failing only costs the callbacks */
    reset(); R.fail_class = NV_SEMAPHORE_SURFACE; open_rm();
    CHECK(nvga_ce_start(&RM) == NV_OK && !RM.ce.bound && RM.ce.st.wake_poll == 1);
    nvga_rm_close(&RM);
    /* 8 MiB staging refused: 4 MiB */
    reset(); R.fail_sys_bytes = 8u << 20; open_rm();
    CHECK(nvga_ce_start(&RM) == NV_OK && RM.ce.stage_bytes == (4u << 20));
    nvga_rm_close(&RM);
    CHECK(R.cpu_maps == R.cpu_unmaps && R.gpu_maps == R.gpu_unmaps);
    /* not coherent: no copy engine (staging would be uncached) */
    reset(); R.coherent = 0; open_rm();
    CHECK(nvga_ce_start(&RM) == NV_ERR_NOT_SUPPORTED && RM.ce.init_step == 4);
    nvga_rm_close(&RM);
    /* a kext without wake/sleep (the family's positional initialiser of A3m): no RM call at all, BAR1 */
    reset();
    struct nvga_rm_sys old = { .copy = s_copy, .log = s_log, .now_ns = s_now };   /* { 0, copy, log, now } */
    CHECK(nvga_rm_open(&RM, &PTRS, 0, 0x2d, 0, 0, &old) == NV_OK);
    nvga_rm_backend(&RM, &BE);
    uint32_t h = vram(0x10000);
    unsigned objects = live_objects();
    pattern(0x10000, 1);
    CHECK(BE.copy(BE.ctx, h, 0, 0x10000, 1) == NV_OK && RM.ce.state == NVGA_CE_UNAVAILABLE && RM.ce.init_step == 1);
    CHECK(live_objects() == objects && R.cpu_maps == 1 && memcmp(obj(h)->mem, SYS, 0x10000) == 0);
    nvga_rm_close(&RM);
}

static void test_holds(void)
{
    /* a writer's semaphore surface (index 3): wait by callback, by polling, timeout; arm, disarm, unref while armed */
    reset(); open_rm();
    uint32_t ref = 0;
    CHECK(BE.sem_ref(BE.ctx, WRITER_CLIENT, WRITER_SURF, 3, &ref) == NV_OK && ref);
    R.writer_target = 10; R.writer_after = 3;
    CHECK(nvga_rm_sem_wait(&RM, ref, 10, 1000000000ull, 5000000ull) == NV_OK);
    CHECK(RM.ce.st.wake_callback == 1 && R.callbacks == 1 && R.sleeps == 3);
    CHECK(nvga_rm_sem_wait(&RM, ref, 10, 1000000000ull, 5000000ull) == NV_OK && RM.ce.st.waits == 1);   /* reached: no wait */
    /* polling: no callbacks */
    R.no_callbacks = 1; R.writer_target = 11; R.writer_after = 2;
    CHECK(nvga_rm_sem_wait(&RM, ref, 11, 1000000000ull, 5000000ull) == NV_OK && RM.ce.st.wake_poll == 1);
    R.no_callbacks = 0;
    /* timeout: unregistered afterwards */
    unsigned unreg = R.unregisters;
    CHECK(nvga_rm_sem_wait(&RM, ref, 12, 50000000ull, 5000000ull) == NV_ERR_TIMEOUT && R.unregisters == unreg + 1);
    /* the RM refusing the unregister (callback in flight): an orphan, freed by the callback when it comes */
    R.fail_unregister_once = 1;
    CHECK(nvga_rm_sem_wait(&RM, ref, 12, 50000000ull, 5000000ull) == NV_ERR_TIMEOUT && RM.ce.st.orphans == 1);
    unsigned orphan = NVGA_RM_WAITERS;
    for (unsigned i = 0; i < NVGA_RM_WAITERS; i++) if (RM.waiter[i].state == 4) orphan = i;
    CHECK(orphan < NVGA_RM_WAITERS);
    *(uint64_t *) (obj(R.writer_mem)->mem + 3 * R.sem_size) = 12;
    fire(RM.sem[ref - 1].h_surface);
    CHECK(orphan < NVGA_RM_WAITERS && RM.waiter[orphan].state == 0);
    /* arm: registered and left to the callback */
    CHECK(nvga_rm_sem_arm(&RM, ref, 12) == NV_ERR_ALREADY_SIGNALLED);
    CHECK(nvga_rm_sem_arm(&RM, ref, 13) == NV_OK);
    unsigned gen = RM.gen;
    *(uint64_t *) (obj(R.writer_mem)->mem + 3 * R.sem_size) = 13;
    fire(RM.sem[ref - 1].h_surface);
    CHECK(RM.gen == gen + 1);
    for (unsigned i = 0; i < NVGA_RM_WAITERS; i++) CHECK(RM.waiter[i].state == 0);
    /* armed, then disarmed */
    CHECK(nvga_rm_sem_arm(&RM, ref, 20) == NV_OK && nvga_rm_sem_arm(&RM, ref, 22) == NV_OK);
    CHECK(nvga_rm_sem_arm(&RM, ref, 20) == NV_OK);
    unreg = R.unregisters;
    nvga_rm_sem_disarm(&RM, ref, 21);               /* nothing armed for 21: nothing goes */
    CHECK(R.unregisters == unreg);
    nvga_rm_sem_disarm(&RM, ref, 20);               /* one of the two at 20, the other and 22 stay */
    CHECK(R.unregisters == unreg + 1);
    unsigned armed = 0;
    for (unsigned i = 0; i < NVGA_RM_WAITERS; i++) armed += RM.waiter[i].state != 0;
    CHECK(armed == 2);
    nvga_rm_sem_disarm(&RM, ref, 20);
    nvga_rm_sem_disarm(&RM, ref, 22);
    CHECK(R.unregisters == unreg + 3);
    for (unsigned i = 0; i < NVGA_RM_WAITERS; i++) CHECK(RM.waiter[i].state == 0);
    /* the same through the core's backend ops: off until nvga_rm_sem_wakeups, and never without sys.wake */
    unsigned regs = R.registers;
    CHECK(BE.sem_arm && BE.sem_disarm && BE.sem_arm(BE.ctx, ref, 30) == NV_ERR_NOT_SUPPORTED && R.registers == regs);
    nvga_rm_sem_wakeups(&RM, 1);
    CHECK(BE.sem_arm(BE.ctx, ref, 30) == NV_OK);
    unreg = R.unregisters;
    BE.sem_disarm(BE.ctx, ref, 30);
    CHECK(R.unregisters == unreg + 1);
    void (*wake)(void *, volatile uint32_t *) = RM.sys.wake;
    RM.sys.wake = 0;
    regs = R.registers;
    CHECK(BE.sem_arm(BE.ctx, ref, 31) == NV_ERR_NOT_SUPPORTED && R.registers == regs);
    RM.sys.wake = wake;
    nvga_rm_sem_wakeups(&RM, 0);
    for (unsigned i = 0; i < NVGA_RM_WAITERS; i++) CHECK(RM.waiter[i].state == 0);
    /* armed, then the reference dropped: unregistered before the surface goes */
    CHECK(nvga_rm_sem_arm(&RM, ref, 21) == NV_OK);
    unreg = R.unregisters;
    BE.sem_unref(BE.ctx, ref);
    CHECK(R.unregisters == unreg + 1);
    for (unsigned i = 0; i < NVGA_RM_WAITERS; i++) CHECK(RM.waiter[i].state == 0);
    CHECK(nvga_rm_sem_wait(&RM, ref, 1, 1, 1) == NV_ERR_INVALID_ARGUMENT && nvga_rm_sem_arm(&RM, ref, 1) == NV_ERR_INVALID_ARGUMENT);
    nvga_rm_close(&RM);
    CHECK(R.gpu_errors == 0);
}

/* ---- P7: nvga_rm_blit ---- */
#define BW 256u          /* pixels of a line                                  */
#define BH 64u           /* lines                                             */
#define BP 1280u         /* pitch: 1024 bytes of pixels and 256 bytes of pad  */
static unsigned char REF[BP * BH], REF2[BP * BH];
static void bpattern(unsigned char *m, unsigned seed) { for (unsigned i = 0; i < BP * BH; i++) m[i] = (unsigned char) (i * 7 + seed + (i >> 9)); }
/* what nvga_rm_blit must leave: a row-wise memmove, in the order memmove would use when in place */
static void ref_copy(unsigned char *d, const unsigned char *s, uint64_t doff, uint64_t soff, uint32_t w, uint32_t lines)
{
    if (d == s && doff > soff) { for (uint32_t i = lines; i--; ) memmove(d + doff + (uint64_t) i * BP, s + soff + (uint64_t) i * BP, w); }
    else for (uint32_t i = 0; i < lines; i++) memmove(d + doff + (uint64_t) i * BP, s + soff + (uint64_t) i * BP, w);
}
static void ref_fill(unsigned char *d, uint64_t off, uint32_t w, uint32_t lines, uint32_t v, uint32_t bpp)
{
    for (uint32_t i = 0; i < lines; i++) for (uint32_t x = 0; x < w; x += bpp) memcpy(d + off + (uint64_t) i * BP + x, &v, bpp);
}
static struct nvga_rm_blit bcopy_req(uint32_t d, uint32_t s, uint64_t doff, uint64_t soff, uint32_t w, uint32_t lines)
{ return (struct nvga_rm_blit){ .dst = d, .src = s, .dst_off = doff, .src_off = soff, .dst_pitch = BP, .src_pitch = BP, .width_bytes = w, .lines = lines }; }

static void blit_cases(uint32_t h1, uint32_t h2, int ce)
{
    unsigned char *m1 = obj(h1)->mem, *m2 = obj(h2)->mem;
    const unsigned l0 = R.launches;
    /* between two memories: a 100x40 rectangle from (3, 5) to (17, 9) */
    bpattern(m1, 1); bpattern(m2, 2); memcpy(REF, m2, sizeof REF);
    struct nvga_rm_blit b = bcopy_req(h2, h1, 9 * BP + 17 * 4, 5 * BP + 3 * 4, 100 * 4, 40);
    CHECK(nvga_rm_blit(&RM, &b) == NV_OK);
    ref_copy(REF, m1, b.dst_off, b.src_off, b.width_bytes, b.lines);
    CHECK(memcmp(m2, REF, sizeof REF) == 0);
    CHECK(ce ? R.launches == l0 + 40 : R.launches == l0);
    /* in place, down and right (a scroll): lines from the bottom up */
    bpattern(m1, 3); memcpy(REF, m1, sizeof REF);
    b = bcopy_req(h1, h1, 12 * BP + 40 * 4, 2 * BP + 0, 200 * 4, 50);
    CHECK(nvga_rm_blit(&RM, &b) == NV_OK);
    ref_copy(REF, REF, b.dst_off, b.src_off, b.width_bytes, b.lines);
    CHECK(memcmp(m1, REF, sizeof REF) == 0);
    /* in place, up */
    bpattern(m1, 4); memcpy(REF, m1, sizeof REF);
    b = bcopy_req(h1, h1, 1 * BP + 8, 7 * BP + 8, 128 * 4, 50);
    CHECK(nvga_rm_blit(&RM, &b) == NV_OK);
    ref_copy(REF, REF, b.dst_off, b.src_off, b.width_bytes, b.lines);
    CHECK(memcmp(m1, REF, sizeof REF) == 0);
    /* in place, the same lines shifted right by 3 pixels: each line overlaps itself (the copy engine stages it) */
    bpattern(m1, 5); memcpy(REF, m1, sizeof REF);
    b = bcopy_req(h1, h1, 4 * BP + 12, 4 * BP, 200 * 4, 30);
    const unsigned l1 = R.launches;
    CHECK(nvga_rm_blit(&RM, &b) == NV_OK);
    ref_copy(REF, REF, b.dst_off, b.src_off, b.width_bytes, b.lines);
    CHECK(memcmp(m1, REF, sizeof REF) == 0);
    CHECK(ce ? R.launches == l1 + 60 : R.launches == l1);
    /* and shifted left */
    bpattern(m1, 6); memcpy(REF, m1, sizeof REF);
    b = bcopy_req(h1, h1, 4 * BP, 4 * BP + 20, 200 * 4, 30);
    CHECK(nvga_rm_blit(&RM, &b) == NV_OK);
    ref_copy(REF, REF, b.dst_off, b.src_off, b.width_bytes, b.lines);
    CHECK(memcmp(m1, REF, sizeof REF) == 0);
    /* fills: 4, 2 and 1-byte pixels; the colour is cut to the pixel */
    bpattern(m2, 7); memcpy(REF, m2, sizeof REF);
    struct nvga_rm_blit f = { .dst = h2, .dst_off = 3 * BP + 16, .dst_pitch = BP, .width_bytes = 64 * 4, .lines = 20, .fill = 0xff336699u, .bpp = 4 };
    CHECK(nvga_rm_blit(&RM, &f) == NV_OK);
    ref_fill(REF, f.dst_off, f.width_bytes, f.lines, f.fill, 4);
    f = (struct nvga_rm_blit){ .dst = h2, .dst_off = 30 * BP + 2, .dst_pitch = BP, .width_bytes = 50 * 2, .lines = 10, .fill = 0xabcd1234u, .bpp = 2 };
    CHECK(nvga_rm_blit(&RM, &f) == NV_OK);
    ref_fill(REF, f.dst_off, f.width_bytes, f.lines, 0x1234u, 2);
    f = (struct nvga_rm_blit){ .dst = h2, .dst_off = 50 * BP + 1, .dst_pitch = BP, .width_bytes = 77, .lines = 5, .fill = 0x5au, .bpp = 1 };
    CHECK(nvga_rm_blit(&RM, &f) == NV_OK);
    ref_fill(REF, f.dst_off, f.width_bytes, f.lines, 0x5au, 1);
    CHECK(memcmp(m2, REF, sizeof REF) == 0);
    /* onto itself: nothing to do */
    b = bcopy_req(h1, h1, BP, BP, 64, 4);
    const unsigned l2 = R.launches;
    CHECK(nvga_rm_blit(&RM, &b) == NV_OK && R.launches == l2);
}

static void test_blit(void)
{
    reset(); open_rm();
    uint32_t h1 = vram(BP * BH), h2 = vram(BP * BH);
    /* through the copy engine */
    blit_cases(h1, h2, 1);
    CHECK(RM.ce.state == NVGA_CE_READY && RM.ce.st.blit_ce == 8 && RM.ce.st.blit_bar1 == 0 && R.fills == 35 && R.gpu_errors == 0);
    /* through BAR1 */
    nvga_ce_set_mode(&RM, NVGA_COPY_BAR1);
    const unsigned maps = R.cpu_maps, unmaps = R.cpu_unmaps;
    blit_cases(h1, h2, 0);
    CHECK(RM.ce.st.blit_bar1 == 8 && R.cpu_maps > maps && R.cpu_maps - maps == R.cpu_unmaps - unmaps);
    nvga_ce_set_mode(&RM, NVGA_COPY_AUTO);
    /* what is refused before anything is touched */
    struct nvga_rm_blit b = bcopy_req(h2, h1, 0, 0, 64, 4);
    b.dst = 0x1234; CHECK(nvga_rm_blit(&RM, &b) == NV_ERR_INVALID_ARGUMENT);
    b = bcopy_req(h2, h1, 200 * BP, 0, 64, 4); CHECK(nvga_rm_blit(&RM, &b) == NV_ERR_INVALID_ARGUMENT);   /* past the end */
    b = bcopy_req(h2, h1, 0, 0, 64, 0); CHECK(nvga_rm_blit(&RM, &b) == NV_ERR_INVALID_ARGUMENT);
    b = bcopy_req(h2, h1, 0, 0, 64, 4); b.src_pitch = 32; CHECK(nvga_rm_blit(&RM, &b) == NV_ERR_INVALID_ARGUMENT);   /* pitch < width */
    b = bcopy_req(h1, h1, BP + 4, BP, 64, 4); b.src_pitch = BP * 2; CHECK(nvga_rm_blit(&RM, &b) == NV_ERR_INVALID_ARGUMENT);   /* in place, two pitches */
    struct nvga_rm_blit f = { .dst = h2, .dst_pitch = BP, .width_bytes = 6, .lines = 1, .bpp = 4 };
    CHECK(nvga_rm_blit(&RM, &f) == NV_ERR_INVALID_ARGUMENT);
    f.bpp = 3; f.width_bytes = 6; CHECK(nvga_rm_blit(&RM, &f) == NV_ERR_INVALID_ARGUMENT);
    CHECK(nvga_rm_blit(&RM, 0) == NV_ERR_INVALID_ARGUMENT);
    /* the copy engine hangs during a copy between two memories: BAR1 redoes it */
    unsigned char *m1 = obj(h1)->mem, *m2 = obj(h2)->mem;
    R.hang = 1;
    bpattern(m1, 8); bpattern(m2, 9); memcpy(REF, m2, sizeof REF);
    b = bcopy_req(h2, h1, 2 * BP, 0, 512, 20);
    CHECK(nvga_rm_blit(&RM, &b) == NV_OK && RM.ce.state == NVGA_CE_BROKEN && RM.ce.st.blit_bar1 == 9);
    ref_copy(REF, m1, b.dst_off, b.src_off, b.width_bytes, b.lines);
    CHECK(memcmp(m2, REF, sizeof REF) == 0);
    /* from then on BAR1, in place too */
    memcpy(REF2, m1, sizeof REF2);
    b = bcopy_req(h1, h1, 6 * BP, 2 * BP, 512, 20);
    CHECK(nvga_rm_blit(&RM, &b) == NV_OK && RM.ce.st.blit_bar1 == 10);
    ref_copy(REF2, REF2, b.dst_off, b.src_off, b.width_bytes, b.lines);
    CHECK(memcmp(m1, REF2, sizeof REF2) == 0);
    nvga_rm_close(&RM);
    /* an in-place copy whose push was sent when the copy engine hung is not redone through BAR1 (it would read lines
       the GPU may already have moved): the timeout */
    reset(); open_rm();
    h1 = vram(BP * BH);
    CHECK(nvga_ce_start(&RM) == NV_OK);
    R.hang = 1;
    b = bcopy_req(h1, h1, 6 * BP, 2 * BP, 512, 20);
    CHECK(nvga_rm_blit(&RM, &b) == NV_ERR_TIMEOUT && RM.ce.st.blit_bar1 == 0);
    nvga_rm_close(&RM);
    /* BAR1 over more than one 16 MiB window: an in-place scroll of 1200 lines of 16 KiB, down then up */
    reset(); open_rm();
    nvga_ce_set_mode(&RM, NVGA_COPY_BAR1);
    const uint32_t P = 16384, L = 1300;
    h1 = vram((uint64_t) P * L);
    unsigned char *big = obj(h1)->mem, *ref = malloc((size_t) P * L);
    for (uint64_t i = 0; i < (uint64_t) P * L; i++) big[i] = (unsigned char) (i * 13 + (i >> 14));
    memcpy(ref, big, (size_t) P * L);
    b = (struct nvga_rm_blit){ .dst = h1, .src = h1, .dst_off = 100ull * P + 64, .src_off = 64, .dst_pitch = P, .src_pitch = P, .width_bytes = P - 128, .lines = 1200 };
    const unsigned w0 = R.cpu_maps;
    CHECK(nvga_rm_blit(&RM, &b) == NV_OK && R.cpu_maps - w0 >= 2);
    for (uint32_t i = 1200; i--; ) memmove(ref + b.dst_off + (uint64_t) i * P, ref + b.src_off + (uint64_t) i * P, b.width_bytes);
    CHECK(memcmp(big, ref, (size_t) P * L) == 0);
    b.dst_off = 64; b.src_off = 90ull * P + 64;
    CHECK(nvga_rm_blit(&RM, &b) == NV_OK);
    for (uint32_t i = 0; i < 1200; i++) memmove(ref + b.dst_off + (uint64_t) i * P, ref + b.src_off + (uint64_t) i * P, b.width_bytes);
    CHECK(memcmp(big, ref, (size_t) P * L) == 0 && R.cpu_maps == R.cpu_unmaps);
    free(ref);
    nvga_rm_close(&RM);
    /* mode CE without a channel: the error, no BAR1 */
    reset(); R.coherent = 0; open_rm();
    h1 = vram(BP * BH); h2 = vram(BP * BH);
    nvga_ce_set_mode(&RM, NVGA_COPY_CE);
    b = bcopy_req(h2, h1, 0, 0, 64, 4);
    CHECK(nvga_rm_blit(&RM, &b) == NV_ERR_NOT_SUPPORTED && RM.ce.st.blit_bar1 == 0);
    nvga_ce_set_mode(&RM, NVGA_COPY_AUTO);
    CHECK(nvga_rm_blit(&RM, &b) == NV_OK && RM.ce.st.blit_bar1 == 1);
    nvga_rm_close(&RM);
    CHECK(R.gpu_errors == 0);
}


/* 0.6.43: page-on and page-off of a plane of 832-byte rows into video memory of 896-byte rows, through the copy engine
 * (multi-line, chunks of whole rows) and through BAR1 (row by row) */
static void test_copy_rows(void)
{
    reset(); open_rm();
    CHECK(BE.copy_rows != NULL);
    const uint32_t sp = 832, vp = 896, rows = 12000;   /* 12000 x 832 = 9.5 MiB: two staging chunks */
    const uint64_t n = (uint64_t) sp * rows;
    uint32_t h = vram((uint64_t) vp * rows);
    pattern(n, 7);
    CHECK(BE.copy_rows(BE.ctx, h, 0x5000, sp, vp, sp, rows, 1) == NV_OK && R.multi == 2 && RM.ce.st.ce_copies == 1);
    int ok = 1;
    for (uint32_t r = 0; r < rows && ok; r++) ok = memcmp((unsigned char *) obj(h)->mem + (uint64_t) r * vp, SYS + (uint64_t) r * sp, sp) == 0;
    CHECK(ok);
    memset(SYS, 0, n);
    CHECK(BE.copy_rows(BE.ctx, h, 0x5000, sp, vp, sp, rows, 0) == NV_OK && R.multi == 4);
    CHECK(same_as_pattern(n, 7));
    nvga_ce_set_mode(&RM, NVGA_COPY_BAR1);
    memset(SYS, 0, n);
    CHECK(BE.copy_rows(BE.ctx, h, 0x5000, sp, vp, sp, rows, 0) == NV_OK && R.multi == 4 && RM.ce.st.bar1_copies == 1);
    CHECK(same_as_pattern(n, 7));
    memset(obj(h)->mem, 0, (size_t) vp * rows);
    CHECK(BE.copy_rows(BE.ctx, h, 0x5000, sp, vp, sp, rows, 1) == NV_OK && RM.ce.st.bar1_copies == 2);
    ok = 1;
    for (uint32_t r = 0; r < rows && ok; r++) ok = memcmp((unsigned char *) obj(h)->mem + (uint64_t) r * vp, SYS + (uint64_t) r * sp, sp) == 0;
    CHECK(ok);
    CHECK(BE.copy_rows(BE.ctx, h, 0x5000, sp, vp, sp, rows + 1000, 1) == NV_ERR_INVALID_ARGUMENT);   /* past the memory */
    nvga_rm_close(&RM);
    CHECK(R.gpu_errors == 0);
}

/* PA4: the copy engine on the surface's own pages: no staging copy, the registration kept and reused, given back on
 * forget and close, and the staging buffers when the RM refuses page lists (an NVGRM without them) */
static void test_host_pages(void)
{
    reset(); host_wires = host_unwires = host_lists = host_fail = 0;
    last_error = 0;
    CHECK(nvga_rm_open(&RM, &PTRS, 0, 0x2d, 0, 0, &SYSH) == NV_OK);
    nvga_rm_backend(&RM, &BE);
    const uint32_t sp = 832, vp = 896, rows = 12000;
    const uint64_t n = (uint64_t) sp * rows;
    uint32_t h = vram((uint64_t) vp * rows);
    pattern(n, 9);
    unsigned s0 = sys_calls;
    CHECK(BE.copy_rows(BE.ctx, h, 0x5000, sp, vp, sp, rows, 1) == NV_OK);
    CHECK(sys_calls == s0 && RM.ce.st.host_maps == 1 && RM.ce.st.host_copies == 1 && R.os_descs == 1 && host_lists == 0);
    int ok = 1;
    for (uint32_t r = 0; r < rows && ok; r++) ok = memcmp((unsigned char *) obj(h)->mem + (uint64_t) r * vp, SYS + (uint64_t) r * sp, sp) == 0;
    CHECK(ok);
    memset(SYS, 0, n);
    CHECK(BE.copy_rows(BE.ctx, h, 0x5000, sp, vp, sp, rows, 0) == NV_OK && same_as_pattern(n, 9));   /* page-off in place */
    CHECK(RM.ce.st.host_hits == 1 && RM.ce.st.host_maps == 1 && host_wires == 1 && sys_calls == s0);
    uint32_t h2 = vram(4u << 20);                                   /* the whole-plane copy, one line */
    pattern(4u << 20, 3);
    CHECK(BE.copy(BE.ctx, h2, 0x5000, 4u << 20, 1) == NV_OK && memcmp(obj(h2)->mem, SYS, 4u << 20) == 0 && sys_calls == s0);
    const unsigned um = R.gpu_unmaps;
    nvga_ce_host_forget(&RM, 0x5000);
    CHECK(host_unwires == 1 && R.gpu_unmaps == um + 1 && RM.ce.host_bytes == 0);
    nvga_ce_host_forget(&RM, 0x5000);                               /* twice: nothing left */
    CHECK(host_unwires == 1);
    CHECK(BE.copy_rows(BE.ctx, h, 0x5000, sp, vp, sp, rows, 1) == NV_OK && RM.ce.st.host_maps == 2 && host_wires == 2);
    nvga_rm_close(&RM);                                             /* close gives the pages back */
    CHECK(host_unwires == 2 && R.gpu_errors == 0);
    /* the RM refuses page lists: staging, asked once, nothing left wired */
    reset(); host_wires = host_unwires = 0;
    R.fail_class = NV01_MEMORY_SYSTEM_OS_DESCRIPTOR; R.fail_status = NV_ERR_NOT_SUPPORTED;
    CHECK(nvga_rm_open(&RM, &PTRS, 0, 0x2d, 0, 0, &SYSH) == NV_OK);
    nvga_rm_backend(&RM, &BE);
    h = vram((uint64_t) vp * rows);
    pattern(n, 5); s0 = sys_calls;
    CHECK(BE.copy_rows(BE.ctx, h, 0x5000, sp, vp, sp, rows, 1) == NV_OK && sys_calls > s0 && RM.ce.host_status == NV_ERR_NOT_SUPPORTED);
    CHECK(BE.copy_rows(BE.ctx, h, 0x5000, sp, vp, sp, rows, 1) == NV_OK && host_wires == 1 && host_unwires == 1);
    ok = 1;
    for (uint32_t r = 0; r < rows && ok; r++) ok = memcmp((unsigned char *) obj(h)->mem + (uint64_t) r * vp, SYS + (uint64_t) r * sp, sp) == 0;
    CHECK(ok);
    nvga_rm_close(&RM);
    /* the kext cannot list the pages: staging for that copy, asked again next time */
    reset(); host_wires = host_unwires = 0; host_fail = 1;
    CHECK(nvga_rm_open(&RM, &PTRS, 0, 0x2d, 0, 0, &SYSH) == NV_OK);
    nvga_rm_backend(&RM, &BE);
    h = vram((uint64_t) vp * rows);
    CHECK(BE.copy_rows(BE.ctx, h, 0x5000, sp, vp, sp, rows, 1) == NV_OK && RM.ce.st.host_refused == 1 && RM.ce.host_status == 0);
    host_fail = 0;
    nvga_rm_close(&RM);
    CHECK(R.gpu_errors == 0 && host_wires == host_unwires && host_keeps == 0);
    /* H1: a hung channel keeps the pages: not unwired, and kept against the caller's release */
    reset(); host_wires = host_unwires = 0;
    CHECK(nvga_rm_open(&RM, &PTRS, 0, 0x2d, 0, 0, &SYSH) == NV_OK);
    nvga_rm_backend(&RM, &BE);
    h = vram((uint64_t) vp * rows);
    CHECK(BE.copy_rows(BE.ctx, h, 0x5000, sp, vp, sp, rows, 1) == NV_OK && host_wires == 1);
    RM.ce.state = NVGA_CE_BROKEN;
    nvga_ce_host_forget(&RM, 0x5000);
    CHECK(host_keeps == 1 && host_unwires == 0 && RM.ce.host_bytes == 0);
    nvga_rm_close(&RM);
}

static void s_suspend_step(void) { if (suspend_in_wait) { suspend_in_wait = 0; pm_epochs++; asleep_ends = 1; R.hang = 1; } }

static void test_sleep(void)
{
    /* the machine sleeps with a copy in flight: its wait times out, and the second one, awake, sees it land */
    reset(); open_rm();
    const uint64_t n = 1u << 20;
    uint32_t h = vram(n);
    CHECK(nvga_ce_start(&RM) == NV_OK);
    pattern(n, 7);
    suspend_in_wait = 1;
    R.hang = 1;
    CHECK(BE.copy(BE.ctx, h, 0, n, 1) == NV_OK);
    CHECK(RM.ce.state == NVGA_CE_READY && RM.ce.st.timeouts == 1 && RM.ce.st.bar1_copies == 0);
    CHECK(memcmp(obj(h)->mem, SYS, n) == 0);
    nvga_rm_close(&RM);
}

static void test_sleep_no_doorbell(void)
{
    /* still asleep when the doorbell is due: not rung; the wait times out, and it is rung once awake */
    reset(); open_rm();
    const uint64_t n = 1u << 20;
    uint32_t h = vram(n);
    CHECK(nvga_ce_start(&RM) == NV_OK);
    pattern(n, 9);
    nvga_ce_set_mode(&RM, NVGA_COPY_CE);
    CHECK(BE.copy(BE.ctx, h, 0, n, 1) == NV_OK);   /* maps h: the next gate taken is the doorbell's */
    memset(obj(h)->mem, 0, n);
    const unsigned seen = R.kicks_seen;
    pm_refuse = 1;
    CHECK(BE.copy(BE.ctx, h, 0, n, 1) == NV_OK);
    CHECK(RM.ce.state == NVGA_CE_READY && RM.ce.st.timeouts == 1 && R.kicks_seen > seen);
    CHECK(memcmp(obj(h)->mem, SYS, n) == 0);
    /* BAR1: the CPU's copy and blit are inside the gate, so a suspend waits for them */
    nvga_ce_set_mode(&RM, NVGA_COPY_BAR1);
    pm_copy_check = 1;
    CHECK(BE.copy(BE.ctx, h, 0, n, 1) == NV_OK);
    CHECK(BE.copy_rows(BE.ctx, h, 0, 4096, 4096, 4096, 16, 1) == NV_OK);
    pm_copy_check = 0;
    nvga_rm_close(&RM);
}

int main(void)
{
    test_bringup();
    test_copies();
    test_wrap();
    test_polling();
    test_broken();
    test_sleep();
    test_sleep_no_doorbell();
    test_unavailable();
    test_holds();
    test_blit();
    test_copy_rows();
    test_host_pages();
    reset();
    CHECK(lock_takes > 0 && lock_depth == 0 && lock_max >= 1);   /* A1: every entry took and gave back the CE's lock */
    CHECK(pm_copy_outside == 0);   /* BAR1 copies hold the gate */
    CHECK(pm_takes > 0 && pm_depth == 0 && pm_max == 1);   /* the gate: always given back, never nested */
    printf("nvga ce: %d/%d checks passed\n", checks - fails, checks);
    return fails != 0;
}
