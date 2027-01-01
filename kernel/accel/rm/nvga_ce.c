/* SPDX-License-Identifier: GPL-3.0-only
 * NVGA A4 (D-A12): page-on/off through a copy engine of NVGA's own RM client, and waits that wake by semaphore-surface
 * callback. See nvga_rm.h and 2508c38b:docs/historico/diseno/NVGA-A4-copy-engine.md.
 *
 * The channel is NVKMS's kernel CE channel (src/common/unix/nvidia-push/src/nvidia-push-init.c, nvkms-difr.c and
 * nvkms-rm.c AllocGpuVASpace from the selected NVIDIA release) built through the same RM ops NVKMS calls (rm_kernel_rmapi_op): the client's
 * default VA space as NV01_MEMORY_VIRTUAL, notifiers and the error context DMA, a naturally aligned pushbuffer with
 * its GPFIFO, USERD in video memory, the GPFIFO channel on COPY(i), BIND and SCHEDULE, the work-submit token, the
 * usermode doorbell, the CE object and its SET_OBJECT. The copy methods are UVM's memcopy for this class family
 * (uvm_turing_ce.c, with Ampere's DISABLE_PLC from Ampere on and Hopper's COPY_TYPE DEFAULT), the completion is nvidia-push's
 * timeline release (nvPushReleaseTimelineSemaphore: host SEM_* with WFI, then NON_STALL_INTERRUPT), into a semaphore
 * surface of NVGA's own bound to the channel on the CE's nonstall notifier, so that REGISTER_WAITER callbacks fire.
 *
 * Callers serialise every entry point (the accelerator's family lock, NVGA-0 §6); the only concurrent code is the
 * waiter callback, which touches its waiter's state and rm->gen and calls sys.wake, nothing else.
 */
#include "nvga_rm_int.h"

#include "class/cl0002.h"
#include "class/cl003e.h"
#include "class/cl0040.h"
#include "class/cl0070.h"
#include "class/cl0071.h"
#include "class/cl00da.h"
#include "class/cl2080_notification.h"
#include "class/cl50a0.h"
#include "class/cla06fsubch.h"
#include "class/clb0b5sw.h"
#include "class/clc361.h"
#include "class/clc46f.h"
#include "class/clc56f.h"
#include "class/clc5b5.h"
#include "class/clc661.h"
#include "class/clc7b5.h"
#include "class/clc86f.h"
#include "class/clc8b5.h"
#include "class/clc96f.h"
#include "class/clc9b5.h"
#include "class/clca6f.h"
#include "class/clcab5.h"
#include "alloc/alloc_channel.h"
#include "nvgputypes.h"

#define CE_LOCK(rm)   do { if ((rm)->sys.lock) (rm)->sys.lock((rm)->sys.ctx); } while (0)
#define CE_UNLOCK(rm) do { if ((rm)->sys.unlock) (rm)->sys.unlock((rm)->sys.ctx); } while (0)
#include "ctrl/ctrl0080/ctrl0080gpu.h"
#include "ctrl/ctrl00da.h"
#include "ctrl/ctrl2080/ctrl2080bus.h"
#include "ctrl/ctrl2080/ctrl2080ce.h"
#include "ctrl/ctrl2080/ctrl2080gpu.h"
#include "ctrl/ctrl2080/ctrl2080fb.h"
#include "ctrl/ctrl906f.h"
#include "ctrl/ctrla06f/ctrla06fgpfifo.h"
#include "ctrl/ctrlc36f.h"

_Static_assert(sizeof(NV0080_CTRL_GPU_GET_CLASSLIST_V2_PARAMS) <= sizeof(((struct nvga_ce *)0)->scratch), "scratch");
_Static_assert(sizeof(NV2080_CTRL_GPU_GET_ENGINES_V2_PARAMS) <= sizeof(((struct nvga_ce *)0)->scratch), "scratch");
_Static_assert(sizeof(NV_CHANNEL_ALLOC_PARAMS) <= sizeof(((struct nvga_ce *)0)->scratch), "scratch");
_Static_assert(sizeof(NVOS10_EVENT_KERNEL_CALLBACK_EX) == sizeof(((struct nvga_rm_waiter *)0)->cb), "callback");
_Static_assert(__builtin_offsetof(BlackwellBControlGPFifo, GPPut) == 0x8c && __builtin_offsetof(HopperAControlGPFifo, GPPut) == 0x8c &&
               __builtin_offsetof(BlackwellAControlGPFifo, GPPut) == 0x8c && __builtin_offsetof(AmpereAControlGPFifo, GPPut) == 0x8c,
               "USERD GPPut");
_Static_assert((NVGA_CE_GP_ENTRIES & (NVGA_CE_GP_ENTRIES - 1)) == 0, "GPFIFO entries: a power of 2");

/* free -> busy (being set up or torn down by its owner) -> armed (registered, its owner waits) -> fired (the callback
 * ran) -> free. orphan: its owner gave up but the RM is already calling it back. detached: registered for a hold, nobody
 * waits on it. The callback frees orphans and detached waiters itself. */
enum { W_FREE = 0, W_BUSY, W_ARMED, W_FIRED, W_ORPHAN, W_DETACHED };

/* The steps of the bring-up, for rm->ce.init_step (the log and the selftest say where it stopped). */
enum {
    S_SYS = 1, S_CLASSES, S_ENGINE, S_COHERENCE, S_VA, S_USERMODE, S_NOTIFIERS, S_ERROR_CTXDMA, S_PUSHBUFFER, S_USERD,
    S_CHANNEL, S_BIND, S_SCHEDULE, S_USERD_MAP, S_TOKEN, S_CE_OBJECT, S_CLASS_ENGINE, S_TIMELINE, S_SEMSURF, S_BIND_SEMSURF,
    S_STAGING, S_FIRST_PUSH
};

#define NOTIF_ERROR  NV_CHANNELGPFIFO_NOTIFICATION_TYPE_ERROR
#define NOTIF_TOKEN  NV_CHANNELGPFIFO_NOTIFICATION_TYPE__SIZE_1     /* nvidia-push: __SIZE_1 + subdevice index */
#define NOTIF_COUNT  (NV_CHANNELGPFIFO_NOTIFICATION_TYPE__SIZE_1 + NV_MAX_SUBDEVICES)   /* NV_PUSH_NUM_INTERNAL_NOTIFIERS */
#define WAIT_NOT_REACHED 0xffffffffu

static uint64_t now(struct nvga_rm *rm) { return rm->sys.now_ns ? rm->sys.now_ns(rm->sys.ctx) : 0; }
static uint32_t lo32(uint64_t v) { return (uint32_t) v; }
static uint32_t hi32(uint64_t v) { return (uint32_t) (v >> 32); }

/* ---- waiters (REGISTER_WAITER callbacks) ---- */

static int cas(volatile uint32_t *p, uint32_t old, uint32_t new_value)
{
    return __atomic_compare_exchange_n(p, &old, new_value, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE);
}

/* The RM's notification context (sem_surf.c _semsurfNotifyCompleted through osEventNotification): mark the waiter,
 * bump the generation, wake. The RM drops the listener right after this call, so it fires at most once. */
static void waiter_callback(void *arg, void *data, NvHandle event, NvU32 info, NvU32 status)
{
    struct nvga_rm_waiter *w = arg;
    struct nvga_rm *rm = w->rm;
    (void) data; (void) event; (void) info; (void) status;
    uint32_t old = __atomic_exchange_n(&w->state, W_FIRED, __ATOMIC_ACQ_REL);
    if (old == W_ORPHAN || old == W_DETACHED)        /* nobody waits on it: free it here */
        __atomic_store_n(&w->state, W_FREE, __ATOMIC_RELEASE);
    __atomic_fetch_add(&rm->gen, 1, __ATOMIC_ACQ_REL);
    if (rm->sys.wake)
        rm->sys.wake(rm->sys.ctx, &rm->gen);
}

static uint32_t waiter_arm(struct nvga_rm *rm, uint32_t h_surface, uint64_t index, uint64_t value,
                           struct nvga_rm_waiter **out)
{
    struct nvga_rm_waiter *w = 0;
    for (uint32_t i = 0; !w && i < NVGA_RM_WAITERS; i++)
        if (cas(&rm->waiter[i].state, W_FREE, W_BUSY))
            w = &rm->waiter[i];
    if (!w)
        return NV_ERR_INSUFFICIENT_RESOURCES;
    NVOS10_EVENT_KERNEL_CALLBACK_EX *cb = (NVOS10_EVENT_KERNEL_CALLBACK_EX *) (void *) w->cb;
    w->h_surface = h_surface;
    w->index = index;
    w->value = value;
    w->rm = rm;
    cb->func = waiter_callback;
    cb->arg = w;
    __atomic_store_n(&w->state, W_ARMED, __ATOMIC_RELEASE);
    NV_SEMAPHORE_SURFACE_CTRL_REGISTER_WAITER_PARAMS p;
    nvga_zero(&p, sizeof p);
    p.index = index;
    p.waitValue = value;
    p.newValue = 0;
    p.notificationHandle = (NvU64) (uintptr_t) cb;   /* a kernel client passes the callback itself (sem_surf.c) */
    uint32_t st = nvga_rm_control(rm, h_surface, NV_SEMAPHORE_SURFACE_CTRL_CMD_REGISTER_WAITER, &p, sizeof p);
    if (st != NV_OK) {                               /* nothing registered (ALREADY_SIGNALLED notifies nobody) */
        __atomic_store_n(&w->state, W_FREE, __ATOMIC_RELEASE);
        return st;
    }
    *out = w;
    return NV_OK;
}

/* The waiter's wait is over: unregister it unless it fired. When the RM refuses (the callback is already on its way),
 * the waiter becomes an orphan the callback frees. */
static void waiter_done(struct nvga_rm *rm, struct nvga_rm_waiter *w)
{
    if (cas(&w->state, W_ARMED, W_BUSY)) {
        NV_SEMAPHORE_SURFACE_CTRL_UNREGISTER_WAITER_PARAMS p;
        nvga_zero(&p, sizeof p);
        p.index = w->index;
        p.waitValue = w->value;
        p.notificationHandle = (NvU64) (uintptr_t) w->cb;
        if (nvga_rm_control(rm, w->h_surface, NV_SEMAPHORE_SURFACE_CTRL_CMD_UNREGISTER_WAITER, &p, sizeof p) == NV_OK) {
            __atomic_store_n(&w->state, W_FREE, __ATOMIC_RELEASE);
            return;
        }
        if (cas(&w->state, W_BUSY, W_ORPHAN)) {
            rm->ce.st.orphans++;
            return;
        }
    }
    __atomic_store_n(&w->state, W_FREE, __ATOMIC_RELEASE);   /* it fired */
}

/* Before the surface h is freed: disarm what is armed on it. after_free: the RM deleted its listeners with it, so an
 * orphan of h will never be called back: free it. */
void nvga_rm_waiters_drop(struct nvga_rm *rm, uint32_t h, int after_free)
{
    for (uint32_t i = 0; i < NVGA_RM_WAITERS; i++) {
        struct nvga_rm_waiter *w = &rm->waiter[i];
        if (w->h_surface != h)
            continue;
        if (!after_free && (w->state == W_ARMED || cas(&w->state, W_DETACHED, W_ARMED)))
            waiter_done(rm, w);
        else if (after_free && !cas(&w->state, W_ORPHAN, W_FREE))
            cas(&w->state, W_DETACHED, W_FREE);
    }
}

/* Wait until reached() says so: a waiter on (h_surface, index, value) when h_surface is not 0, then sleep on rm->gen,
 * polling every poll_ns as a backstop, at most timeout_ns. */
uint32_t nvga_rm_wait(struct nvga_rm *rm, uint32_t h_surface, uint64_t index, uint64_t value, uint64_t timeout_ns,
                      uint64_t poll_ns, nvga_reached_fn reached, uint32_t arg)
{
    uint32_t err = WAIT_NOT_REACHED;
    if (reached(rm, arg, value, &err))
        return NV_OK;
    if (err != WAIT_NOT_REACHED)
        return err;
    if (!rm->sys.sleep || !rm->sys.now_ns)
        return NV_ERR_NOT_SUPPORTED;
    struct nvga_ce_stats *st = &rm->ce.st;
    st->waits++;
    struct nvga_rm_waiter *w = 0;
    if (h_surface) {
        uint32_t r = waiter_arm(rm, h_surface, index, value, &w);
        if (r == NV_ERR_ALREADY_SIGNALLED) {
            st->already++;
            return NV_OK;
        }
        if (r != NV_OK) {
            st->register_failed++;
            nvga_lg(rm, "REGISTER_WAITER failed, polling", value, r);
            w = 0;
        }
    }
    if (!w && poll_ns > 100000)
        poll_ns = 100000;                            /* no callback: DIFR's 100 us polling */
    const uint64_t t0 = now(rm);
    uint32_t result = NV_ERR_TIMEOUT;
    int slept = 0, by_callback = 0;
    for (;;) {
        uint32_t seen = __atomic_load_n(&rm->gen, __ATOMIC_ACQUIRE);
        err = WAIT_NOT_REACHED;
        if (reached(rm, arg, value, &err)) {
            result = NV_OK;
            break;
        }
        if (err != WAIT_NOT_REACHED) {
            result = err;
            break;
        }
        if (now(rm) - t0 >= timeout_ns)
            break;
        rm->sys.sleep(rm->sys.ctx, &rm->gen, seen, poll_ns);
        slept = 1;
        by_callback = __atomic_load_n(&rm->gen, __ATOMIC_ACQUIRE) != seen;
    }
    if (result == NV_OK && slept)
        by_callback ? st->wake_callback++ : st->wake_poll++;
    if (result == NV_ERR_TIMEOUT)
        st->timeouts++;
    if (w)
        waiter_done(rm, w);
    return result;
}

/* ---- holds: waits on a writer's semaphore surface (rm->sem[], A4) ---- */

static struct nvga_rm_sem *sem_of(struct nvga_rm *rm, uint32_t sem_ref)
{
    if (sem_ref == 0 || sem_ref > NVGA_RM_MAX_SEM || !rm->sem[sem_ref - 1].h_surface)
        return 0;
    return &rm->sem[sem_ref - 1];
}

static int sem_reached(struct nvga_rm *rm, uint32_t sem_ref, uint64_t value, uint32_t *err)
{
    (void) err;
    return nvga_sem_value(&rm->sem[sem_ref - 1]) >= value;
}

uint32_t nvga_rm_sem_arm(struct nvga_rm *rm, uint32_t sem_ref, uint64_t value)
{
    struct nvga_rm_sem *e = sem_of(rm, sem_ref);
    if (!e)
        return NV_ERR_INVALID_ARGUMENT;
    if (nvga_sem_value(e) >= value)
        return NV_ERR_ALREADY_SIGNALLED;
    struct nvga_rm_waiter *w = 0;
    uint32_t st = waiter_arm(rm, e->h_surface, e->index, value, &w);
    if (st != NV_OK)
        return st;
    if (!cas(&w->state, W_ARMED, W_DETACHED)) {      /* it fired already */
        __atomic_store_n(&w->state, W_FREE, __ATOMIC_RELEASE);
        return NV_ERR_ALREADY_SIGNALLED;
    }
    return NV_OK;
}

void nvga_rm_sem_disarm(struct nvga_rm *rm, uint32_t sem_ref, uint64_t value)
{
    struct nvga_rm_sem *e = sem_of(rm, sem_ref);
    if (!e)
        return;
    for (uint32_t i = 0; i < NVGA_RM_WAITERS; i++)
        if (rm->waiter[i].h_surface == e->h_surface && rm->waiter[i].index == e->index &&
            rm->waiter[i].value == value && cas(&rm->waiter[i].state, W_DETACHED, W_ARMED)) {
            waiter_done(rm, &rm->waiter[i]);
            return;
        }
}

uint32_t nvga_rm_sem_wait(struct nvga_rm *rm, uint32_t sem_ref, uint64_t value, uint64_t timeout_ns, uint64_t poll_ns)
{
    struct nvga_rm_sem *e = sem_of(rm, sem_ref);
    if (!e)
        return NV_ERR_INVALID_ARGUMENT;
    return nvga_rm_wait(rm, e->h_surface, e->index, value, timeout_ns, poll_ns, sem_reached, sem_ref);
}

/* ---- memory ---- */

static uint32_t map_cpu(struct nvga_rm *rm, uint32_t parent, uint32_t h, uint64_t bytes, uint64_t *cpu)
{
    nvidia_kernel_rmapi_ops_t o;
    nvga_zero(&o, sizeof o);
    o.op = NV04_MAP_MEMORY;
    o.params.mapMemory.hClient = rm->h_client;
    o.params.mapMemory.hDevice = parent;
    o.params.mapMemory.hMemory = h;
    o.params.mapMemory.offset = 0;
    o.params.mapMemory.length = bytes;
    nvga_call(rm, &o);
    if (o.params.mapMemory.status == NV_OK)
        *cpu = (uint64_t) (uintptr_t) NvP64_VALUE(o.params.mapMemory.pLinearAddress);
    return o.params.mapMemory.status;
}

static void unmap_cpu(struct nvga_rm *rm, uint32_t parent, uint32_t h, uint64_t cpu)
{
    nvidia_kernel_rmapi_ops_t u;
    nvga_zero(&u, sizeof u);
    u.op = NV04_UNMAP_MEMORY;
    u.params.unmapMemory.hClient = rm->h_client;
    u.params.unmapMemory.hDevice = parent;
    u.params.unmapMemory.hMemory = h;
    u.params.unmapMemory.pLinearAddress = NV_PTR_TO_NvP64((void *) (uintptr_t) cpu);
    nvga_call(rm, &u);
    if (u.params.unmapMemory.status != NV_OK)
        nvga_lg(rm, "ce: unmap failed", h, u.params.unmapMemory.status);
}

/* NV04_MAP_MEMORY_DMA into VA object h_dma (a ctxdma-like NV01_MEMORY_VIRTUAL, or the pushbuffer's NV50_MEMORY_VIRTUAL
 * whose offset comes back absolute): the GPU VA. */
static uint32_t map_gpu(struct nvga_rm *rm, uint32_t h_dma, uint32_t h, uint64_t bytes, uint32_t flags, uint64_t *gpu)
{
    nvidia_kernel_rmapi_ops_t o;
    nvga_zero(&o, sizeof o);
    o.op = NV04_MAP_MEMORY_DMA;
    o.params.mapMemoryDma.hClient = rm->h_client;
    o.params.mapMemoryDma.hDevice = rm->h_device;
    o.params.mapMemoryDma.hDma = h_dma;
    o.params.mapMemoryDma.hMemory = h;
    o.params.mapMemoryDma.offset = 0;
    o.params.mapMemoryDma.length = bytes;
    o.params.mapMemoryDma.flags = flags;
    o.params.mapMemoryDma.dmaOffset = 0;
    nvga_call(rm, &o);
    if (o.params.mapMemoryDma.status == NV_OK)
        *gpu = o.params.mapMemoryDma.dmaOffset;
    return o.params.mapMemoryDma.status;
}

static void unmap_gpu(struct nvga_rm *rm, uint32_t h_dma, uint32_t h, uint64_t gpu)
{
    nvidia_kernel_rmapi_ops_t u;
    nvga_zero(&u, sizeof u);
    u.op = NV04_UNMAP_MEMORY_DMA;
    u.params.unmapMemoryDma.hClient = rm->h_client;
    u.params.unmapMemoryDma.hDevice = rm->h_device;
    u.params.unmapMemoryDma.hDma = h_dma;
    u.params.unmapMemoryDma.hMemory = h;
    u.params.unmapMemoryDma.dmaOffset = gpu;
    nvga_call(rm, &u);
    if (u.params.unmapMemoryDma.status != NV_OK)
        nvga_lg(rm, "ce: GPU unmap failed", h, u.params.unmapMemoryDma.status);
}

/* System memory the way UVM allocates it through the same RM API (nv_gpu_ops.c, LOCATION_PCI, cached on the coherent
 * x86 platforms): NV01_MEMORY_SYSTEM under the device, a kernel mapping, and a GPU mapping in h_dma unless h_dma is 0.
 * attr carries the coherency; gpu_flags the snoop mode. */
static uint32_t buf_alloc(struct nvga_rm *rm, struct nvga_ce_buf *b, uint64_t bytes, uint32_t coherency,
                          uint32_t h_dma, uint32_t gpu_flags)
{
    NV_MEMORY_ALLOCATION_PARAMS p;
    nvga_zero(&p, sizeof p);
    p.owner = NVGA_RM_HEAP_OWNER;
    p.type = NVOS32_TYPE_IMAGE;
    p.size = bytes;
    p.attr = DRF_DEF(OS32, _ATTR, _LOCATION, _PCI) | DRF_NUM(OS32, _ATTR, _COHERENCY, coherency) |
             DRF_DEF(OS32, _ATTR, _PAGE_SIZE, _4KB) | DRF_DEF(OS32, _ATTR, _PHYSICALITY, _NONCONTIGUOUS);
    uint32_t h, st, tries = 0;
    do {
        h = nvga_new_handle(rm);
        st = nvga_rm_alloc(rm, rm->h_device, h, NV01_MEMORY_SYSTEM, &p);
    } while (nvga_handle_taken(st, &tries));
    if (st != NV_OK)
        return st;
    b->h = h;
    b->bytes = bytes;
    st = map_cpu(rm, rm->h_device, h, bytes, &b->cpu);
    if (st == NV_OK && h_dma)
        st = map_gpu(rm, h_dma, h, bytes, gpu_flags, &b->gpu);
    return st;
}

static void buf_free(struct nvga_rm *rm, struct nvga_ce_buf *b, uint32_t h_dma)
{
    if (b->gpu)
        unmap_gpu(rm, h_dma, b->h, b->gpu);
    if (b->cpu)
        unmap_cpu(rm, rm->h_device, b->h, b->cpu);
    if (b->h)
        nvga_rm_free(rm, rm->h_device, b->h);
    nvga_zero(b, sizeof *b);
}

/* ---- the channel ---- */

static int has_class(const NV0080_CTRL_GPU_GET_CLASSLIST_V2_PARAMS *cl, uint32_t c)
{
    for (uint32_t i = 0; i < cl->numClasses && i < NV0080_CTRL_GPU_CLASSLIST_MAX_SIZE; i++)
        if (cl->classList[i] == c)
            return 1;
    return 0;
}

static uint32_t pick_classes(struct nvga_rm *rm)
{
    struct nvga_ce *ce = &rm->ce;
    NV0080_CTRL_GPU_GET_CLASSLIST_V2_PARAMS *cl = (void *) ce->scratch;
    nvga_zero(cl, sizeof *cl);
    uint32_t st = nvga_rm_control(rm, rm->h_device, NV0080_CTRL_CMD_GPU_GET_CLASSLIST_V2, cl, sizeof *cl);
    if (st != NV_OK)
        return st;
    /* the card's engine classes, two a line, for `xnvg informe`: what to look at when a generation nobody has run fails */
    uint32_t one = 0;
    for (uint32_t i = 0; i < cl->numClasses && i < NV0080_CTRL_GPU_CLASSLIST_MAX_SIZE; i++) {
        const uint32_t c = cl->classList[i];
        if (c < 0xc000u)
            continue;
        if (!one)
            one = c;
        else
            nvga_lg(rm, "ce: RM classes", one, c), one = 0;
    }
    if (one)
        nvga_lg(rm, "ce: RM classes", one, 0);
    /* nvidia-push GetChannelClassAndUserDSize, newest first; the methods used here exist from Turing on */
    static const struct { uint32_t cls, userd; } host[] = {
        { BLACKWELL_CHANNEL_GPFIFO_B, sizeof(BlackwellBControlGPFifo) },
        { BLACKWELL_CHANNEL_GPFIFO_A, sizeof(BlackwellAControlGPFifo) },
        { HOPPER_CHANNEL_GPFIFO_A, sizeof(HopperAControlGPFifo) },
        { AMPERE_CHANNEL_GPFIFO_A, sizeof(AmpereAControlGPFifo) },
        { TURING_CHANNEL_GPFIFO_A, sizeof(TuringAControlGPFifo) },
    };
    static const uint32_t copy[] = { BLACKWELL_DMA_COPY_B, BLACKWELL_DMA_COPY_A, HOPPER_DMA_COPY_A, AMPERE_DMA_COPY_B, TURING_DMA_COPY_A };
    for (uint32_t i = 0; !ce->host_class && i < sizeof host / sizeof host[0]; i++)
        if (has_class(cl, host[i].cls))
            ce->host_class = host[i].cls, ce->userd_size = host[i].userd;
    for (uint32_t i = 0; !ce->ce_class && i < sizeof copy / sizeof copy[0]; i++)
        if (has_class(cl, copy[i]))
            ce->ce_class = copy[i];
    ce->usermode_class = has_class(cl, HOPPER_USERMODE_A) ? HOPPER_USERMODE_A
                       : has_class(cl, VOLTA_USERMODE_A) ? VOLTA_USERMODE_A : 0;
    if (!ce->host_class || !ce->ce_class || !ce->usermode_class || !has_class(cl, NV01_MEMORY_VIRTUAL))
        return NV_ERR_NOT_SUPPORTED;
    return NV_OK;
}

/* A copy engine that is not the graphics CE (DIFR's rule), preferring one that reads and writes system memory. */
static uint32_t pick_engine(struct nvga_rm *rm)
{
    struct nvga_ce *ce = &rm->ce;
    NV2080_CTRL_GPU_GET_ENGINES_V2_PARAMS *en = (void *) ce->scratch;
    nvga_zero(en, sizeof *en);
    uint32_t st = nvga_rm_control(rm, rm->h_subdevice, NV2080_CTRL_CMD_GPU_GET_ENGINES_V2, en, sizeof *en);
    if (st != NV_OK)
        return st;
    uint32_t first = 0, best = 0;
    for (uint32_t i = 0; i < en->engineCount && i < NV2080_GPU_MAX_ENGINES_LIST_SIZE; i++) {
        uint32_t e = en->engineList[i];
        if (!NV2080_ENGINE_TYPE_IS_COPY(e))
            continue;
        NV2080_CTRL_CE_GET_CAPS_V2_PARAMS caps;
        nvga_zero(&caps, sizeof caps);
        caps.ceEngineType = e;
        if (nvga_rm_control(rm, rm->h_subdevice, NV2080_CTRL_CMD_CE_GET_CAPS_V2, &caps, sizeof caps) != NV_OK ||
            NV2080_CTRL_CE_GET_CAP(caps.capsTbl, NV2080_CTRL_CE_CAPS_CE_GRCE))
            continue;
        if (!first)
            first = e;
        if (!best && NV2080_CTRL_CE_GET_CAP(caps.capsTbl, NV2080_CTRL_CE_CAPS_CE_SYSMEM_READ) &&
            NV2080_CTRL_CE_GET_CAP(caps.capsTbl, NV2080_CTRL_CE_CAPS_CE_SYSMEM_WRITE))
            best = e;
    }
    ce->engine = best ? best : first;
    if (!ce->engine)
        return NV_ERR_NOT_SUPPORTED;
    ce->ce_index = NV2080_ENGINE_TYPE_COPY_IDX(ce->engine);
    return NV_OK;
}

/* NV2080_CTRL_CMD_BUS_GET_INFO COHERENT_DMA_FLAGS, as nvidia-push GetCoherenceFlags */
static uint32_t query_coherence(struct nvga_rm *rm)
{
    NV2080_CTRL_BUS_INFO info;
    nvga_zero(&info, sizeof info);
    info.index = NV2080_CTRL_BUS_INFO_INDEX_COHERENT_DMA_FLAGS;
    NV2080_CTRL_BUS_GET_INFO_PARAMS p;
    nvga_zero(&p, sizeof p);
    p.busInfoListSize = 1;
    p.busInfoList = NV_PTR_TO_NvP64(&info);
    uint32_t st = nvga_rm_control(rm, rm->h_subdevice, NV2080_CTRL_CMD_BUS_GET_INFO, &p, sizeof p);
    if (st == NV_OK)
        rm->ce.coherent = FLD_TEST_DRF(2080_CTRL_BUS_INFO, _COHERENT_DMA_FLAGS, _GPUGART, _TRUE, info.data);
    return st;
}

static uint32_t snoop_flags(struct nvga_ce *ce)
{
    return DRF_DEF(OS46, _FLAGS, _ACCESS, _READ_WRITE) | DRF_DEF(OS46, _FLAGS, _PAGE_SIZE, _4KB) |
           (ce->coherent ? DRF_DEF(OS46, _FLAGS, _CACHE_SNOOP, _ENABLE) : DRF_DEF(OS46, _FLAGS, _CACHE_SNOOP, _DISABLE));
}

static uint32_t next_pow2(uint64_t v)
{
    uint32_t p = 1;
    while (p < v)
        p <<= 1;
    return p;
}

/* nvidia-push TryAllocAndMapPushbuffer: a naturally aligned NV50_MEMORY_VIRTUAL range (so the pushbuffer never
 * crosses a 2^40 boundary and one PB_EXTENDED_BASE serves it), write-combined system memory, mapped there. */
static uint32_t alloc_pushbuffer(struct nvga_rm *rm)
{
    struct nvga_ce *ce = &rm->ce;
    const uint64_t want = NVGA_CE_PB_BYTES + NVGA_CE_GP_ENTRIES * 8u;
    NV_MEMORY_ALLOCATION_PARAMS va;
    nvga_zero(&va, sizeof va);
    va.owner = NVGA_RM_HEAP_OWNER;
    va.type = NVOS32_TYPE_DMA;
    va.flags = NVOS32_ALLOC_FLAGS_MEMORY_HANDLE_PROVIDED | NVOS32_ALLOC_FLAGS_VIRTUAL | NVOS32_ALLOC_FLAGS_ALIGNMENT_FORCE;
    va.size = want;
    va.alignment = next_pow2(want);
    va.hVASpace = 0;                                 /* the client's default VA space, as NVKMS */
    uint32_t h = nvga_new_handle(rm);
    uint32_t st = nvga_rm_alloc(rm, rm->h_device, h, NV50_MEMORY_VIRTUAL, &va);
    if (st != NV_OK)
        return st;
    ce->h_pb_va = h;
    uint64_t size = va.size > want ? va.size : want; /* the RM may round the range up to its page size */
    st = buf_alloc(rm, &ce->pb, size, NVOS32_ATTR_COHERENCY_WRITE_COMBINE, ce->h_pb_va,
                   DRF_DEF(OS46, _FLAGS, _CACHE_SNOOP, _DISABLE));
    if (st != NV_OK)
        return st;
    if (ce->pb.gpu != va.offset || (hi32(ce->pb.gpu) >> 8) != (hi32(ce->pb.gpu + size - 1) >> 8)) {
        nvga_lg(rm, "ce: pushbuffer VA not where it was reserved", ce->pb.gpu, va.offset);
        return NV_ERR_INVALID_ADDRESS;
    }
    if (ce->host_class < HOPPER_CHANNEL_GPFIFO_A && (hi32(ce->pb.gpu + size - 1) >> 8))
        return NV_ERR_INVALID_ADDRESS;               /* no PB_EXTENDED_BASE before Hopper: 40-bit pushbuffer only */
    return NV_OK;
}

static volatile NvNotification *notifier(struct nvga_ce *ce, uint32_t i)
{
    return (volatile NvNotification *) (uintptr_t) (ce->notif.cpu + i * sizeof(NvNotification));
}

static uint32_t channel_error(struct nvga_ce *ce)
{
    volatile NvNotification *n = notifier(ce, NOTIF_ERROR);
    return n->status == 0xffff ? (n->info32 ? n->info32 : NV_ERR_RC_ERROR) : 0;   /* nvPushCheckChannelError */
}

/* ---- pushing ---- */

static uint32_t hdr(uint32_t subch, uint32_t method, uint32_t count)
{
    return DRF_DEF(C46F, _DMA, _SEC_OP, _INC_METHOD) | DRF_NUM(C46F, _DMA, _METHOD_COUNT, count) |
           DRF_NUM(C46F, _DMA, _METHOD_SUBCHANNEL, subch) | DRF_NUM(C46F, _DMA, _METHOD_ADDRESS, method >> 2);
}

static int timeline_reached(struct nvga_rm *rm, uint32_t arg, uint64_t value, uint32_t *err)
{
    struct nvga_ce *ce = &rm->ce;
    (void) arg;
    __asm__ __volatile__("" ::: "memory");
    if (*(volatile uint64_t *) (uintptr_t) ce->sem.cpu >= value)
        return 1;
    uint32_t e = channel_error(ce);
    if (e)
        *err = e;
    return 0;
}

static void mark_broken(struct nvga_rm *rm, const char *why, uint64_t a, uint32_t st)
{
    /* from here on BAR1 only; the channel, the staging and the VA mappings stay as they are (never freed while the
     * GPU might still touch them) until the client goes at close */
    rm->ce.state = NVGA_CE_BROKEN;
    if (!rm->ce.init_status)
        rm->ce.init_status = st;
    rm->last_status = st;
    nvga_lg(rm, why, a, st);
}

static void kick(struct nvga_rm *rm);

static uint32_t wait_timeline(struct nvga_rm *rm, uint64_t value)
{
    struct nvga_ce *ce = &rm->ce;
    uint32_t st = nvga_rm_wait(rm, ce->bound ? ce->h_semsurf : 0, 0, value, NVGA_CE_WAIT_NS,
                               ce->bound ? 1000000ull : 100000ull, timeline_reached, 0);
    if (st == NV_ERR_TIMEOUT && rm->ptrs.pm_epoch && rm->ptrs.pm_epoch() != ce->pm_epoch) {
        /* the machine slept while this was in flight: kick again and wait once more, awake */
        kick(rm);
        st = nvga_rm_wait(rm, ce->bound ? ce->h_semsurf : 0, 0, value, NVGA_CE_WAIT_NS,
                          ce->bound ? 1000000ull : 100000ull, timeline_reached, 0);
    }
    if (st != NV_OK)
        mark_broken(rm, st == NV_ERR_TIMEOUT ? "ce: timeline timeout (channel taken for hung)" : "ce: channel error",
                    value, st);
    return st;
}

/* Room for `words` method words in the ring. When the ring or the GPFIFO would wrap, wait until the GPU has consumed
 * everything (every push ends with a timeline release behind a WFI), then start over at 0. */
static volatile uint32_t *push_begin(struct nvga_rm *rm, uint32_t words)
{
    struct nvga_ce *ce = &rm->ce;
    if (ce->pb_put + words * 4u > NVGA_CE_PB_BYTES || ce->kicks + 2u >= NVGA_CE_GP_ENTRIES) {
        ce->st.drains++;
        if (wait_timeline(rm, ce->submitted) != NV_OK)
            return 0;
        ce->pb_put = 0;
        ce->kicks = 0;
    }
    return (volatile uint32_t *) (uintptr_t) (ce->pb.cpu + ce->pb_put);
}

/* GPPut and the doorbell (nvidia-push DoorbellKickoff), only with the GPU awake: asleep, both writes would be lost,
 * so none is made and the epoch is left behind for wait_timeline to kick again. Ringing twice is harmless. */
static void kick(struct nvga_rm *rm)
{
    struct nvga_ce *ce = &rm->ce;
    const int in = nvga_pm_enter(rm);
    const int asleep = rm->ptrs.pm_enter && !in;
    ce->pm_epoch = rm->ptrs.pm_epoch ? rm->ptrs.pm_epoch() - (uint32_t) asleep : 0;
    if (asleep)
        return;
    *(volatile uint32_t *) (uintptr_t) (ce->userd + __builtin_offsetof(BlackwellBControlGPFifo, GPPut)) = ce->gp_put;
    __asm__ __volatile__("" ::: "memory");
    *(volatile uint32_t *) (uintptr_t) (ce->usermode + NVC361_NOTIFY_CHANNEL_PENDING) = notifier(ce, NOTIF_TOKEN)->info32;
    if (in)
        rm->ptrs.pm_leave();
}

/* Close the push of n words: the timeline release (nvPushReleaseTimelineSemaphore without the timestamp) and the
 * nonstall interrupt that makes the RM look at the bound semaphore surface; then the GPFIFO entry and the doorbell
 * (nvidia-push nvWriteGpEntry + DoorbellKickoff). The timeline value it will write. */
static uint64_t push_end(struct nvga_rm *rm, volatile uint32_t *p, uint32_t n)
{
    struct nvga_ce *ce = &rm->ce;
    const uint64_t value = ++ce->submitted;
    p[n++] = hdr(0, NVC46F_SEM_ADDR_LO, 5);
    p[n++] = lo32(ce->sem.gpu);
    p[n++] = hi32(ce->sem.gpu);
    p[n++] = lo32(value);
    p[n++] = hi32(value);
    p[n++] = DRF_DEF(C46F, _SEM_EXECUTE, _OPERATION, _RELEASE) | DRF_DEF(C46F, _SEM_EXECUTE, _RELEASE_WFI, _EN) |
             DRF_DEF(C46F, _SEM_EXECUTE, _PAYLOAD_SIZE, _64BIT) | DRF_DEF(C46F, _SEM_EXECUTE, _RELEASE_TIMESTAMP, _DIS);
    p[n++] = hdr(0, NVC46F_NON_STALL_INTERRUPT, 1);
    p[n++] = 0;
    const uint64_t va = ce->pb.gpu + ce->pb_put;
    volatile uint32_t *gp = (volatile uint32_t *) (uintptr_t) (ce->pb.cpu + NVGA_CE_PB_BYTES) + 2u * ce->gp_put;
    gp[0] = DRF_NUM(C86F, _GP_ENTRY0, _GET, lo32(va) >> 2);
    gp[1] = DRF_NUM(C86F, _GP_ENTRY1, _GET_HI, hi32(va)) | DRF_NUM(C86F, _GP_ENTRY1, _LENGTH, n);
    ce->gp_put = (ce->gp_put + 1u) & (NVGA_CE_GP_ENTRIES - 1u);
    ce->pb_put += n * 4u;
    ce->kicks++;
    ce->st.submits++;
    __asm__ __volatile__("sfence" ::: "memory");   /* write-combined pushbuffer and GPFIFO reach memory first */
    kick(rm);
    return value;
}

/* PLC off on the copies, as UVM from Ampere on; Turing's bit stays clear, as UVM leaves it there */
static uint32_t plc_off(const struct nvga_ce *ce)
{
    return ce->ce_class == TURING_DMA_COPY_A ? 0 : DRF_DEF(C7B5, _LAUNCH_DMA, _DISABLE_PLC, _TRUE);
}

/* One pitch-linear copy, src -> dst (GPU VAs), as UVM's memcopy for these classes. */
static uint64_t push_copy(struct nvga_rm *rm, uint64_t dst, uint64_t src, uint32_t bytes)
{
    volatile uint32_t *p = push_begin(rm, 9 + 8);
    if (!p)
        return 0;
    uint32_t n = 0;
    p[n++] = hdr(NVA06F_SUBCHANNEL_COPY_ENGINE, NVC7B5_OFFSET_IN_UPPER, 4);
    p[n++] = hi32(src);
    p[n++] = lo32(src);
    p[n++] = hi32(dst);
    p[n++] = lo32(dst);
    p[n++] = hdr(NVA06F_SUBCHANNEL_COPY_ENGINE, NVC7B5_LINE_LENGTH_IN, 1);
    p[n++] = bytes;
    p[n++] = hdr(NVA06F_SUBCHANNEL_COPY_ENGINE, NVC7B5_LAUNCH_DMA, 1);
    p[n++] = DRF_DEF(C7B5, _LAUNCH_DMA, _DATA_TRANSFER_TYPE, _NON_PIPELINED) |
             DRF_DEF(C7B5, _LAUNCH_DMA, _FLUSH_ENABLE, _TRUE) | DRF_DEF(C7B5, _LAUNCH_DMA, _FLUSH_TYPE, _SYS) |
             DRF_DEF(C7B5, _LAUNCH_DMA, _SEMAPHORE_TYPE, _NONE) | DRF_DEF(C7B5, _LAUNCH_DMA, _INTERRUPT_TYPE, _NONE) |
             DRF_DEF(C7B5, _LAUNCH_DMA, _SRC_MEMORY_LAYOUT, _PITCH) |
             DRF_DEF(C7B5, _LAUNCH_DMA, _DST_MEMORY_LAYOUT, _PITCH) |
             DRF_DEF(C7B5, _LAUNCH_DMA, _MULTI_LINE_ENABLE, _FALSE) |
             DRF_DEF(C7B5, _LAUNCH_DMA, _REMAP_ENABLE, _FALSE) | DRF_DEF(C7B5, _LAUNCH_DMA, _SRC_TYPE, _VIRTUAL) |
             DRF_DEF(C7B5, _LAUNCH_DMA, _DST_TYPE, _VIRTUAL) | plc_off(&rm->ce);
    return push_end(rm, p, n);
}

/* ---- bring-up and teardown ---- */

static uint32_t fail(struct nvga_rm *rm, uint32_t step, uint32_t st)
{
    rm->ce.init_step = step;
    rm->ce.init_status = st;
    rm->last_status = st;
    nvga_lg(rm, "ce: unavailable (step, status)", step, st);
    return st;
}

static void teardown(struct nvga_rm *rm)
{
    struct nvga_ce *ce = &rm->ce;
    if (ce->bound) {
        NV_SEMAPHORE_SURFACE_CTRL_UNBIND_CHANNEL_PARAMS u;
        nvga_zero(&u, sizeof u);
        u.hChannel = ce->h_channel;
        u.numNotifyIndices = 1;
        u.notifyIndices[0] = NV2080_NOTIFIERS_CE(ce->ce_index);
        nvga_rm_control(rm, ce->h_semsurf, NV_SEMAPHORE_SURFACE_CTRL_CMD_UNBIND_CHANNEL, &u, sizeof u);
        ce->bound = 0;
    }
    if (ce->h_semsurf) {
        nvga_rm_waiters_drop(rm, ce->h_semsurf, 0);
        nvga_rm_free(rm, rm->h_subdevice, ce->h_semsurf);
        nvga_rm_waiters_drop(rm, ce->h_semsurf, 1);
    }
    if (ce->h_ce)
        nvga_rm_free(rm, ce->h_channel, ce->h_ce);
    if (ce->userd)
        unmap_cpu(rm, rm->h_subdevice, ce->h_userd, ce->userd);
    if (ce->h_channel)
        nvga_rm_free(rm, rm->h_device, ce->h_channel);
    if (ce->h_userd)
        nvga_rm_free(rm, rm->h_device, ce->h_userd);
    for (int i = 1; i >= 0; i--)
        buf_free(rm, &ce->stage[i], ce->h_va);
    buf_free(rm, &ce->sem, ce->h_va);
    buf_free(rm, &ce->pb, ce->h_pb_va);
    if (ce->h_pb_va)
        nvga_rm_free(rm, rm->h_device, ce->h_pb_va);
    if (ce->h_error)
        nvga_rm_free(rm, rm->h_device, ce->h_error);
    buf_free(rm, &ce->notif, 0);
    if (ce->usermode)
        unmap_cpu(rm, rm->h_subdevice, ce->h_usermode, ce->usermode);
    if (ce->h_usermode)
        nvga_rm_free(rm, rm->h_subdevice, ce->h_usermode);
    if (ce->h_va)
        nvga_rm_free(rm, rm->h_device, ce->h_va);
    ce->h_semsurf = ce->h_ce = ce->h_channel = ce->h_userd = ce->h_pb_va = ce->h_error = ce->h_usermode = ce->h_va = 0;
    ce->userd = ce->usermode = 0;
    ce->stage_bytes = 0;
}

static uint32_t bring_up(struct nvga_rm *rm)
{
    struct nvga_ce *ce = &rm->ce;
    uint32_t st;
    if (!rm->sys.wake || !rm->sys.sleep || !rm->sys.now_ns || !rm->sys.copy)
        return fail(rm, S_SYS, NV_ERR_NOT_SUPPORTED);
    if ((st = pick_classes(rm)) != NV_OK)
        return fail(rm, S_CLASSES, st);
    if ((st = pick_engine(rm)) != NV_OK)
        return fail(rm, S_ENGINE, st);
    if ((st = query_coherence(rm)) != NV_OK)
        return fail(rm, S_COHERENCE, st);
    if (!ce->coherent)                               /* uncached staging would be slower than BAR1: not worth it */
        return fail(rm, S_COHERENCE, NV_ERR_NOT_SUPPORTED);

    /* the client's default VA space, as NVKMS's nvkmsGpuVASpace (nvkms-rm.c AllocGpuVASpace) */
    NV_MEMORY_VIRTUAL_ALLOCATION_PARAMS vas;
    nvga_zero(&vas, sizeof vas);
    vas.offset = 0;
    vas.limit = 0;
    vas.hVASpace = 0;
    uint32_t h = nvga_new_handle(rm);
    if ((st = nvga_rm_alloc(rm, rm->h_device, h, NV01_MEMORY_VIRTUAL, &vas)) != NV_OK)
        return fail(rm, S_VA, st);
    ce->h_va = h;

    /* the doorbell page (nvidia-push AllocUserMode) */
    NV_HOPPER_USERMODE_A_PARAMS um;
    nvga_zero(&um, sizeof um);
    um.bBar1Mapping = NV_TRUE;
    um.bPriv = NV_FALSE;
    h = nvga_new_handle(rm);
    if ((st = nvga_rm_alloc(rm, rm->h_subdevice, h, ce->usermode_class,
                            ce->usermode_class == VOLTA_USERMODE_A ? 0 : &um)) != NV_OK)
        return fail(rm, S_USERMODE, st);
    ce->h_usermode = h;
    if ((st = map_cpu(rm, rm->h_subdevice, h, NVC361_NV_USERMODE__SIZE, &ce->usermode)) != NV_OK)
        return fail(rm, S_USERMODE, st);

    /* notifiers: error at 0, the work-submit token at __SIZE_1 (nvidia-push AllocNotifiers); the RM writes them
     * through the error context DMA */
    if ((st = buf_alloc(rm, &ce->notif, 0x1000, NVOS32_ATTR_COHERENCY_CACHED, 0, 0)) != NV_OK)
        return fail(rm, S_NOTIFIERS, st);
    NV_CONTEXT_DMA_ALLOCATION_PARAMS cd;
    nvga_zero(&cd, sizeof cd);
    cd.hMemory = ce->notif.h;
    cd.flags = DRF_DEF(OS03, _FLAGS, _MAPPING, _KERNEL) | DRF_DEF(OS03, _FLAGS, _HASH_TABLE, _DISABLE);
    cd.offset = 0;
    cd.limit = NOTIF_COUNT * sizeof(NvNotification) - 1;
    h = nvga_new_handle(rm);
    if ((st = nvga_rm_alloc(rm, rm->h_device, h, NV01_CONTEXT_DMA, &cd)) != NV_OK)
        return fail(rm, S_ERROR_CTXDMA, st);
    ce->h_error = h;
    notifier(ce, NOTIF_ERROR)->status = NV2080_SUBDEVICE_NOTIFICATION_STATUS_IN_PROGRESS;

    if ((st = alloc_pushbuffer(rm)) != NV_OK)
        return fail(rm, S_PUSHBUFFER, st);

    /* USERD in video memory (nvidia-push nvDmaAllocUserD, a GPU with a framebuffer) */
    NV_MEMORY_ALLOCATION_PARAMS ud;
    nvga_zero(&ud, sizeof ud);
    ud.owner = NVGA_RM_HEAP_OWNER;
    ud.type = NVOS32_TYPE_DMA;
    ud.size = ce->userd_size;
    ud.attr = DRF_DEF(OS32, _ATTR, _LOCATION, _VIDMEM) | DRF_DEF(OS32, _ATTR, _PAGE_SIZE, _4KB) |
              DRF_DEF(OS32, _ATTR, _COHERENCY, _UNCACHED);
    ud.flags = NVOS32_ALLOC_FLAGS_ALIGNMENT_FORCE | NVOS32_ALLOC_FLAGS_PERSISTENT_VIDMEM;
    ud.alignment = ce->userd_size;
    h = nvga_new_handle(rm);
    if ((st = nvga_rm_alloc(rm, rm->h_device, h, NV01_MEMORY_LOCAL_USER, &ud)) != NV_OK)
        return fail(rm, S_USERD, st);
    ce->h_userd = h;

    /* the channel (nvidia-push AllocChannelObject) */
    NV_CHANNEL_ALLOC_PARAMS *ch = (void *) ce->scratch;   /* large: off the stack */
    nvga_zero(ch, sizeof *ch);
    ch->hObjectError = ce->h_error;
    ch->hObjectBuffer = ce->h_va;
    ch->gpFifoOffset = ce->pb.gpu + NVGA_CE_PB_BYTES;
    ch->gpFifoEntries = NVGA_CE_GP_ENTRIES;
    ch->flags = 0;
    ch->hUserdMemory[0] = ce->h_userd;
    ch->userdOffset[0] = 0;
    ch->engineType = ce->engine;
    h = nvga_new_handle(rm);
    if ((st = nvga_rm_alloc(rm, rm->h_device, h, ce->host_class, ch)) != NV_OK)
        return fail(rm, S_CHANNEL, st);
    ce->h_channel = h;
    NVA06F_CTRL_BIND_PARAMS bind;
    nvga_zero(&bind, sizeof bind);
    bind.engineType = ce->engine;
    if ((st = nvga_rm_control(rm, ce->h_channel, NVA06F_CTRL_CMD_BIND, &bind, sizeof bind)) != NV_OK)
        return fail(rm, S_BIND, st);
    NVA06F_CTRL_GPFIFO_SCHEDULE_PARAMS sch;
    nvga_zero(&sch, sizeof sch);
    sch.bEnable = NV_TRUE;
    if ((st = nvga_rm_control(rm, ce->h_channel, NVA06F_CTRL_CMD_GPFIFO_SCHEDULE, &sch, sizeof sch)) != NV_OK)
        return fail(rm, S_SCHEDULE, st);
    if ((st = map_cpu(rm, rm->h_subdevice, ce->h_userd, ce->userd_size, &ce->userd)) != NV_OK)
        return fail(rm, S_USERD_MAP, st);

    /* the work-submit token, written into the token notifier (nvidia-push RequestChidToken) */
    NVC36F_CTRL_GPFIFO_SET_WORK_SUBMIT_TOKEN_NOTIF_INDEX_PARAMS ti;
    nvga_zero(&ti, sizeof ti);
    ti.index = NOTIF_TOKEN;
    if ((st = nvga_rm_control(rm, ce->h_channel, NVC36F_CTRL_CMD_GPFIFO_SET_WORK_SUBMIT_TOKEN_NOTIF_INDEX, &ti,
                              sizeof ti)) != NV_OK)
        return fail(rm, S_TOKEN, st);
    NVC36F_CTRL_CMD_GPFIFO_GET_WORK_SUBMIT_TOKEN_PARAMS tok;
    nvga_zero(&tok, sizeof tok);
    if ((st = nvga_rm_control(rm, ce->h_channel, NVC36F_CTRL_CMD_GPFIFO_GET_WORK_SUBMIT_TOKEN, &tok, sizeof tok))
        != NV_OK)
        return fail(rm, S_TOKEN, st);

    /* the CE object on that engine (nvkms-difr.c AllocDIFRCopyEngine) and its SET_OBJECT value */
    NVB0B5_ALLOCATION_PARAMETERS cp;
    nvga_zero(&cp, sizeof cp);
    cp.version = NVB0B5_ALLOCATION_PARAMETERS_VERSION_1;
    cp.engineType = ce->engine;
    h = nvga_new_handle(rm);
    if ((st = nvga_rm_alloc(rm, ce->h_channel, h, ce->ce_class, &cp)) != NV_OK)
        return fail(rm, S_CE_OBJECT, st);
    ce->h_ce = h;
    NV906F_CTRL_GET_CLASS_ENGINEID_PARAMS ceid;
    nvga_zero(&ceid, sizeof ceid);
    ceid.hObject = ce->h_ce;
    if ((st = nvga_rm_control(rm, ce->h_channel, NV906F_CTRL_GET_CLASS_ENGINEID, &ceid, sizeof ceid)) != NV_OK)
        return fail(rm, S_CLASS_ENGINE, st);
    ce->class_engine_id = ceid.classEngineID;

    /* the timeline: a semaphore surface of NVGA's own (64-bit semaphores: no max-submitted memory), bound to the
     * channel on its CE's nonstall notifier. Without it the waits poll. */
    if ((st = buf_alloc(rm, &ce->sem, 0x1000, NVOS32_ATTR_COHERENCY_CACHED, ce->h_va, snoop_flags(ce))) != NV_OK)
        return fail(rm, S_TIMELINE, st);
    if ((rm->sem_caps & NV2080_CTRL_FB_GET_SEMAPHORE_SURFACE_LAYOUT_CAPS_64BIT_SEMAPHORES_SUPPORTED) &&
        rm->sem_stride && rm->sem_stride * 2u <= 0x1000u) {
        NV_SEMAPHORE_SURFACE_ALLOC_PARAMETERS ss;
        nvga_zero(&ss, sizeof ss);
        ss.hSemaphoreMem = ce->sem.h;
        ss.hMaxSubmittedMem = 0;
        ss.flags = 0;
        h = nvga_new_handle(rm);
        st = nvga_rm_alloc(rm, rm->h_subdevice, h, NV_SEMAPHORE_SURFACE, &ss);
        if (st == NV_OK) {
            ce->h_semsurf = h;
            NV_SEMAPHORE_SURFACE_CTRL_BIND_CHANNEL_PARAMS b;
            nvga_zero(&b, sizeof b);
            b.hChannel = ce->h_channel;
            b.numNotifyIndices = 1;
            b.notifyIndices[0] = NV2080_NOTIFIERS_CE(ce->ce_index);
            st = nvga_rm_control(rm, ce->h_semsurf, NV_SEMAPHORE_SURFACE_CTRL_CMD_BIND_CHANNEL, &b, sizeof b);
            if (st == NV_OK)
                ce->bound = 1;
            else
                nvga_lg(rm, "ce: semaphore surface bind failed, waits poll", ce->h_semsurf, st);
        } else {
            nvga_lg(rm, "ce: semaphore surface failed, waits poll", ce->sem.h, st);
        }
    } else {
        nvga_lg(rm, "ce: no 64-bit semaphore surfaces, waits poll", rm->sem_caps, rm->sem_stride);
    }

    /* staging: two buffers, 8 MiB each, 1 MiB when that much is not there */
    for (uint64_t bytes = NVGA_CE_STAGE_MAX; bytes >= NVGA_CE_STAGE_MIN && !ce->stage_bytes; bytes >>= 1) {
        st = buf_alloc(rm, &ce->stage[0], bytes, NVOS32_ATTR_COHERENCY_CACHED, ce->h_va, snoop_flags(ce));
        if (st == NV_OK)
            st = buf_alloc(rm, &ce->stage[1], bytes, NVOS32_ATTR_COHERENCY_CACHED, ce->h_va, snoop_flags(ce));
        if (st == NV_OK) {
            ce->stage_bytes = bytes;
        } else {
            buf_free(rm, &ce->stage[1], ce->h_va);
            buf_free(rm, &ce->stage[0], ce->h_va);
        }
    }
    if (!ce->stage_bytes)
        return fail(rm, S_STAGING, st);

    /* the first push: PB_EXTENDED_BASE in GPFIFO entry 0 (Hopper and later, nvidia-push InitGpFifoExtendedBase),
     * then SET_OBJECT of the CE on its subchannel and a release of timeline value 1, waited for */
    ce->gp_put = 0;
    if (ce->host_class >= HOPPER_CHANNEL_GPFIFO_A) {
        volatile uint32_t *gp = (volatile uint32_t *) (uintptr_t) (ce->pb.cpu + NVGA_CE_PB_BYTES);
        gp[0] = DRF_NUM(C86F, _GP_ENTRY0, _PB_EXTENDED_BASE_OPERAND, hi32(ce->pb.gpu) >> 8);
        gp[1] = DRF_DEF(C86F, _GP_ENTRY1, _OPCODE, _SET_PB_SEGMENT_EXTENDED_BASE);
        ce->gp_put = 1;
    }
    ce->pb_put = 0;
    ce->kicks = ce->gp_put;
    ce->submitted = 0;
    *(volatile uint64_t *) (uintptr_t) ce->sem.cpu = 0;
    volatile uint32_t *p = push_begin(rm, 2 + 8);
    p[0] = hdr(NVA06F_SUBCHANNEL_COPY_ENGINE, NVC46F_SET_OBJECT, 1);
    p[1] = ce->class_engine_id;
    ce->state = NVGA_CE_READY;                       /* wait_timeline marks it BROKEN if this push never lands */
    if ((st = wait_timeline(rm, push_end(rm, p, 2))) != NV_OK) {
        ce->init_step = S_FIRST_PUSH;
        ce->init_status = st;
        return st;
    }
    return NV_OK;
}

static uint32_t nvga_ce_start_u(struct nvga_rm *rm)
{
    struct nvga_ce *ce = &rm->ce;
    if (ce->state == NVGA_CE_READY)
        return NV_OK;
    if (ce->state != NVGA_CE_OFF)
        return ce->init_status ? ce->init_status : NV_ERR_INVALID_STATE;
    if (!rm->h_client)
        return NV_ERR_INVALID_STATE;
    const uint64_t t0 = now(rm);
    uint32_t st = bring_up(rm);
    ce->st.init_ns = now(rm) - t0;
    if (st == NV_OK) {
        nvga_lg(rm, "ce: ready (engine, stage bytes)", ce->engine, ce->stage_bytes);
        nvga_lg(rm, "ce: classes (host<<16|ce), callback", ((uint64_t) ce->host_class << 16) | ce->ce_class, ce->bound);
        return NV_OK;
    }
    if (ce->state != NVGA_CE_BROKEN) {               /* nothing was pushed: undo it all */
        ce->state = NVGA_CE_UNAVAILABLE;
        teardown(rm);
    }
    return st;
}

static void nvga_ce_set_mode_u(struct nvga_rm *rm, uint32_t mode)
{
    if (mode <= NVGA_COPY_CE)
        rm->ce.mode = mode;
}

static void host_drop_all(struct nvga_rm *rm);   /* PA4, below */

static void nvga_ce_close_u(struct nvga_rm *rm)
{
    /* a broken channel may still be writing: leave it all to the client free that follows (the RM tears the
     * channel down before it frees the memory) */
    if (rm->ce.state == NVGA_CE_READY && rm->ce.submitted)
        wait_timeline(rm, rm->ce.submitted);
    host_drop_all(rm);                               /* PA4: before the VA space goes */
    if (rm->ce.state != NVGA_CE_BROKEN)
        teardown(rm);
    rm->ce.state = NVGA_CE_OFF;
}

/* ---- copies ---- */

static uint32_t vram_va(struct nvga_rm *rm, struct nvga_rm_mem *m)
{
    if (m->gpu_va)
        return NV_OK;
    uint32_t st = map_gpu(rm, rm->ce.h_va, m->handle, m->bytes, DRF_DEF(OS46, _FLAGS, _ACCESS, _READ_WRITE), &m->gpu_va);
    if (st != NV_OK) {
        m->gpu_va = 0;
        nvga_lg(rm, "ce: video memory GPU map failed", m->handle, st);
    }
    return st;
}

static void nvga_ce_forget_mem_u(struct nvga_rm *rm, struct nvga_rm_mem *m)
{
    if (!m->gpu_va)
        return;
    if (rm->ce.state == NVGA_CE_READY && rm->ce.submitted)
        wait_timeline(rm, rm->ce.submitted);         /* nothing in flight may still use it */
    if (rm->ce.state != NVGA_CE_BROKEN)
        unmap_gpu(rm, rm->ce.h_va, m->handle, m->gpu_va);
    m->gpu_va = 0;                                   /* broken: the free of the memory takes its mappings along */
}

static uint32_t sys_copy(struct nvga_rm *rm, uint64_t cookie, uint64_t off, struct nvga_ce_buf *b, uint64_t n, int to_vram)
{
    return rm->sys.copy(rm->sys.ctx, cookie, off, (volatile void *) (uintptr_t) b->cpu, n, to_vram)
           ? NV_ERR_OPERATING_SYSTEM : NV_OK;
}

static uint64_t push_copy_2d(struct nvga_rm *rm, uint64_t dst, uint64_t src, uint32_t pitch_out, uint32_t pitch_in,
                             uint32_t bytes, uint32_t lines);

/* ---- PA4: the IOSurface's own pages on the copy engine ----
 * As the reference driver: its copy engine reads a surface's locked pages imported as host memory, the CPU never touches
 * them, and the import is kept while the surface keeps its pages. Here the import is NVGA's own: the kext wires the
 * plane's memory descriptor and lists its pages (sys.host_pages), the RM registers them as an OS descriptor
 * (NV01_MEMORY_SYSTEM_OS_DESCRIPTOR, NVOS32_DESCRIPTOR_TYPE_OS_SGT_PTR, NVGRM's struct nvg_sgt; kernel clients only),
 * and they are mapped in the copy engine's VA space as the staging buffers are. Nothing else changes: the same CE
 * copy, the same wait, without the CPU copy to staging. */
static void host_free(struct nvga_rm *rm, struct nvga_ce_hostmap *e)
{
    struct nvga_ce *ce = &rm->ce;
    if (ce->state == NVGA_CE_READY && ce->submitted)
        wait_timeline(rm, ce->submitted);            /* nothing in flight may still use the pages */
    const int broken = ce->state == NVGA_CE_BROKEN;
    if (!broken && e->gpu)
        unmap_gpu(rm, ce->h_va, e->h, e->gpu);
    if (e->h)
        nvga_rm_free(rm, rm->h_device, e->h);
    /* a broken channel may still reach them: they stay wired (and are counted) rather than given back under it */
    if (!broken)
        rm->sys.host_unwire(rm->sys.ctx, e->cookie);
    else {
        if (rm->sys.host_keep)
            rm->sys.host_keep(rm->sys.ctx, e->cookie);
        nvga_lg(rm, "ce: host pages left wired behind a broken channel", e->cookie, e->bytes);
    }
    ce->host_bytes -= e->bytes;
    nvga_zero(e, sizeof *e);
}

static struct nvga_ce_hostmap *host_lru(struct nvga_ce *ce)
{
    struct nvga_ce_hostmap *o = 0;
    for (uint32_t i = 0; i < NVGA_CE_HOSTMAPS; i++)
        if (ce->host[i].cookie && (!o || ce->host[i].used < o->used))
            o = &ce->host[i];
    return o;
}

/* The copy engine's address of the first byte of sys_cookie's memory, registering its pages on first use. Not NV_OK:
 * the caller copies through the staging buffers as before. */
static uint32_t host_map(struct nvga_rm *rm, uint64_t cookie, uint64_t *gpu)
{
    struct nvga_ce *ce = &rm->ce;
    if (!cookie || !rm->sys.host_pages || !rm->sys.host_pages_done || !rm->sys.host_unwire || ce->host_status)
        return NV_ERR_NOT_SUPPORTED;
    struct nvga_ce_hostmap *e = 0, *free_e = 0;
    for (uint32_t i = 0; i < NVGA_CE_HOSTMAPS; i++) {
        if (ce->host[i].cookie == cookie) { e = &ce->host[i]; break; }
        if (!ce->host[i].cookie && !free_e) free_e = &ce->host[i];
    }
    if (e) {
        e->used = ++ce->host_clock;
        ce->st.host_hits++;
        *gpu = e->gpu + e->off;
        return NV_OK;
    }
    const uint64_t *phys = 0;
    uint64_t n = 0;
    uint32_t off = 0;
    if (rm->sys.host_pages(rm->sys.ctx, cookie, &phys, &n, &off) || !phys || !n || off >= 0x1000u) {
        if (phys) rm->sys.host_pages_done(rm->sys.ctx, phys, n);
        ce->st.host_refused++;
        return NV_ERR_OPERATING_SYSTEM;
    }
    const uint64_t bytes = n << 12;
    uint32_t st = NV_OK;
    if (bytes > NVGA_CE_HOSTMAP_BYTES)
        st = NV_ERR_NO_MEMORY;
    while (st == NV_OK && (!free_e || ce->host_bytes + bytes > NVGA_CE_HOSTMAP_BYTES)) {
        struct nvga_ce_hostmap *o = host_lru(ce);
        if (!o) { st = NV_ERR_NO_MEMORY; break; }
        host_free(rm, o);
        ce->st.host_evicted++;
        if (!free_e) free_e = o;
    }
    uint32_t h = 0;
    if (st == NV_OK) {
        struct nvg_sgt sg = { NVG_SGT_MAGIC, 0, n, (const unsigned long long *) phys };   /* 64-bit on both sides */
        /* the descriptor is the RM's {sgt, gem} pair (osCreateOsDescriptorFromSgtPtr reads params->sgt), not the list
         * itself: reinicio15 answered NOT_SUPPORTED (error 86 "while trying to import sgt") for the bare list */
        NVOS32_DESCRIPTOR_TYPE_OS_SGT_PTR_PARAMETERS sp;
        nvga_zero(&sp, sizeof sp);
        sp.sgt = NV_PTR_TO_NvP64(&sg);
        NV_OS_DESC_MEMORY_ALLOCATION_PARAMS p;
        nvga_zero(&p, sizeof p);
        p.type = NVOS32_TYPE_IMAGE;
        p.attr = DRF_DEF(OS32, _ATTR, _LOCATION, _PCI) | DRF_DEF(OS32, _ATTR, _COHERENCY, _CACHED) |
                 DRF_DEF(OS32, _ATTR, _PAGE_SIZE, _4KB) | DRF_DEF(OS32, _ATTR, _PHYSICALITY, _NONCONTIGUOUS);
        p.descriptor = NV_PTR_TO_NvP64(&sp);
        p.limit = bytes - 1;
        p.descriptorType = NVOS32_DESCRIPTOR_TYPE_OS_SGT_PTR;
        uint32_t tries = 0;
        do {
            h = nvga_new_handle(rm);
            st = nvga_rm_alloc(rm, rm->h_device, h, NV01_MEMORY_SYSTEM_OS_DESCRIPTOR, &p);
        } while (nvga_handle_taken(st, &tries));
        if (st != NV_OK) {
            h = 0;
            /* an NVGRM without page lists answers NOT_SUPPORTED for every surface: asked once */
            if (st == NV_ERR_NOT_SUPPORTED || st == NV_ERR_INVALID_ARGUMENT) ce->host_status = st;
            nvga_lg(rm, "ce: the RM did not register the surface's pages (staging instead)", n, st);
        }
    }
    rm->sys.host_pages_done(rm->sys.ctx, phys, n);   /* NVGRM copied the addresses */
    uint64_t va = 0;
    if (st == NV_OK && (st = map_gpu(rm, ce->h_va, h, bytes, snoop_flags(ce), &va)) != NV_OK)
        nvga_lg(rm, "ce: surface pages not mapped on the copy engine (staging instead)", h, st);
    if (st != NV_OK) {
        if (h) nvga_rm_free(rm, rm->h_device, h);
        rm->sys.host_unwire(rm->sys.ctx, cookie);
        ce->st.host_refused++;
        return st;
    }
    *free_e = (struct nvga_ce_hostmap){ .cookie = cookie, .gpu = va, .bytes = bytes, .used = ++ce->host_clock, .h = h,
                                        .off = off };
    ce->host_bytes += bytes;
    ce->st.host_maps++;
    *gpu = va + off;
    return NV_OK;
}

static void host_drop_all(struct nvga_rm *rm)
{
    for (uint32_t i = 0; i < NVGA_CE_HOSTMAPS; i++)
        if (rm->ce.host[i].cookie)
            host_free(rm, &rm->ce.host[i]);
}

static void nvga_ce_host_forget_u(struct nvga_rm *rm, uint64_t cookie)
{
    for (uint32_t i = 0; cookie && i < NVGA_CE_HOSTMAPS; i++)
        if (rm->ce.host[i].cookie == cookie)
            host_free(rm, &rm->ce.host[i]);
}

/* One CE copy straight between the surface's pages and video memory: bytes in one line, or rows rows of row_bytes. */
static uint32_t host_copy(struct nvga_rm *rm, struct nvga_rm_mem *m, uint64_t host_va, uint32_t sys_pitch,
                          uint32_t vram_pitch, uint32_t row_bytes, uint32_t rows, int to_vram)
{
    struct nvga_ce *ce = &rm->ce;
    const uint64_t v = to_vram ? push_copy_2d(rm, m->gpu_va, host_va, vram_pitch, sys_pitch, row_bytes, rows)
                               : push_copy_2d(rm, host_va, m->gpu_va, sys_pitch, vram_pitch, row_bytes, rows);
    if (!v)
        return NV_ERR_INVALID_STATE;
    const uint32_t st = wait_timeline(rm, v);
    if (st == NV_OK)
        ce->st.host_copies++;
    return st;
}

/* Page-off: CE chunk k+1 into the other staging buffer while the kext copies chunk k out.
 * Page-on: the kext fills one staging buffer while the CE drains the other into video memory. */
static uint32_t pipeline(struct nvga_rm *rm, struct nvga_rm_mem *m, uint64_t cookie, uint64_t bytes, int to_vram)
{
    struct nvga_ce *ce = &rm->ce;
    const uint64_t S = ce->stage_bytes;
    const uint64_t chunks = (bytes + S - 1) / S;
    uint64_t v[2] = { 0, 0 };                        /* the timeline value of the push that last used stage[i] */
    uint32_t st = NV_OK;
    uint64_t host = 0;
    if (bytes <= 0xffffffffull && host_map(rm, cookie, &host) == NV_OK)   /* PA4: no staging */
        return host_copy(rm, m, host, (uint32_t) bytes, (uint32_t) bytes, (uint32_t) bytes, 1, to_vram);
#define LEN(k) ((uint32_t) ((k) * S + S <= bytes ? S : bytes - (k) * S))
    if (!to_vram) {
        if (!(v[0] = push_copy(rm, ce->stage[0].gpu, m->gpu_va, LEN(0))))
            return NV_ERR_INVALID_STATE;
        for (uint64_t k = 0; k < chunks && st == NV_OK; k++) {
            if (k + 1 < chunks && !(v[(k + 1) & 1] = push_copy(rm, ce->stage[(k + 1) & 1].gpu,
                                                                m->gpu_va + (k + 1) * S, LEN(k + 1))))
                return NV_ERR_INVALID_STATE;
            if ((st = wait_timeline(rm, v[k & 1])) == NV_OK)
                st = sys_copy(rm, cookie, k * S, &ce->stage[k & 1], LEN(k), 0);
        }
        if (st != NV_OK && ce->state == NVGA_CE_READY && ce->submitted)
            wait_timeline(rm, ce->submitted);        /* the kext failed: let the GPU finish before returning */
        return st;
    }
    for (uint64_t k = 0; k < chunks; k++) {
        if (v[k & 1] && (st = wait_timeline(rm, v[k & 1])) != NV_OK)
            return st;
        if ((st = sys_copy(rm, cookie, k * S, &ce->stage[k & 1], LEN(k), 1)) != NV_OK)
            break;
        if (!(v[k & 1] = push_copy(rm, m->gpu_va + k * S, ce->stage[k & 1].gpu, LEN(k))))
            return NV_ERR_INVALID_STATE;
    }
#undef LEN
    uint32_t w = ce->submitted ? wait_timeline(rm, ce->submitted) : NV_OK;
    return st != NV_OK ? st : w;
}

/* be_copy through the copy engine. NVGA_CE_USE_BAR1 when the caller should copy through BAR1 instead (mode AUTO and
 * the channel is not up, or it broke during this copy: BAR1 then redoes the whole range, the copy being idempotent). */
static uint32_t nvga_ce_copy_u(struct nvga_rm *rm, struct nvga_rm_mem *m, uint64_t cookie, uint64_t bytes, int to_vram)
{
    struct nvga_ce *ce = &rm->ce;
    const int forced = ce->mode == NVGA_COPY_CE;
    if (ce->state == NVGA_CE_OFF)
        nvga_ce_start(rm);
    if (ce->state != NVGA_CE_READY)
        return forced ? (ce->init_status ? ce->init_status : NV_ERR_NOT_SUPPORTED) : NVGA_CE_USE_BAR1;
    uint32_t st = vram_va(rm, m);
    if (st != NV_OK)
        return forced ? st : NVGA_CE_USE_BAR1;
    const uint64_t t0 = now(rm);
    st = pipeline(rm, m, cookie, bytes, to_vram);
    if (st == NV_OK) {
        ce->st.ce_bytes += bytes;
        ce->st.ce_ns += now(rm) - t0;
        ce->st.ce_copies++;
        return NV_OK;
    }
    if (ce->state != NVGA_CE_READY && !forced)
        return NVGA_CE_USE_BAR1;
    return st;
}

/* 0.6.43 (IOSurface rows of 64 bytes): `lines` lines of `bytes` bytes, pitch_in apart at src and pitch_out apart at dst,
 * in one multi-line LAUNCH_DMA (the CE converts the row pitch; UVM's memcopy with MULTI_LINE_ENABLE). */
static uint64_t push_copy_2d(struct nvga_rm *rm, uint64_t dst, uint64_t src, uint32_t pitch_out, uint32_t pitch_in,
                             uint32_t bytes, uint32_t lines)
{
    volatile uint32_t *p = push_begin(rm, 11 + 8);
    if (!p)
        return 0;
    uint32_t n = 0;
    p[n++] = hdr(NVA06F_SUBCHANNEL_COPY_ENGINE, NVC7B5_OFFSET_IN_UPPER, 8);   /* OFFSET_IN/OUT, PITCH_IN/OUT, LINE_LENGTH/COUNT */
    p[n++] = hi32(src);
    p[n++] = lo32(src);
    p[n++] = hi32(dst);
    p[n++] = lo32(dst);
    p[n++] = pitch_in;
    p[n++] = pitch_out;
    p[n++] = bytes;
    p[n++] = lines;
    p[n++] = hdr(NVA06F_SUBCHANNEL_COPY_ENGINE, NVC7B5_LAUNCH_DMA, 1);
    p[n++] = DRF_DEF(C7B5, _LAUNCH_DMA, _DATA_TRANSFER_TYPE, _NON_PIPELINED) |
             DRF_DEF(C7B5, _LAUNCH_DMA, _FLUSH_ENABLE, _TRUE) | DRF_DEF(C7B5, _LAUNCH_DMA, _FLUSH_TYPE, _SYS) |
             DRF_DEF(C7B5, _LAUNCH_DMA, _SEMAPHORE_TYPE, _NONE) | DRF_DEF(C7B5, _LAUNCH_DMA, _INTERRUPT_TYPE, _NONE) |
             DRF_DEF(C7B5, _LAUNCH_DMA, _SRC_MEMORY_LAYOUT, _PITCH) |
             DRF_DEF(C7B5, _LAUNCH_DMA, _DST_MEMORY_LAYOUT, _PITCH) |
             DRF_DEF(C7B5, _LAUNCH_DMA, _MULTI_LINE_ENABLE, _TRUE) |
             DRF_DEF(C7B5, _LAUNCH_DMA, _REMAP_ENABLE, _FALSE) | DRF_DEF(C7B5, _LAUNCH_DMA, _SRC_TYPE, _VIRTUAL) |
             DRF_DEF(C7B5, _LAUNCH_DMA, _DST_TYPE, _VIRTUAL) | plc_off(&rm->ce);
    return push_end(rm, p, n);
}

/* As pipeline, by whole rows: a staging buffer holds rows packed at the system pitch (the IOSurface's own layout, so
 * the kext copies them in one piece), and the CE moves them to or from the video memory's rows. */
static uint32_t pipeline_rows(struct nvga_rm *rm, struct nvga_rm_mem *m, uint64_t cookie, uint32_t sys_pitch,
                              uint32_t vram_pitch, uint32_t row_bytes, uint32_t rows, int to_vram)
{
    struct nvga_ce *ce = &rm->ce;
    const uint32_t R = (uint32_t) (ce->stage_bytes / sys_pitch);   /* rows a staging buffer holds (caller: >= 1) */
    const uint32_t chunks = (rows + R - 1) / R;
    uint64_t v[2] = { 0, 0 };
    uint32_t st = NV_OK;
    uint64_t host = 0;
    if (host_map(rm, cookie, &host) == NV_OK)        /* PA4: the CE converts the rows straight from the surface's pages */
        return host_copy(rm, m, host, sys_pitch, vram_pitch, row_bytes, rows, to_vram);
#define ROWS(k) ((k) * R + R <= rows ? R : rows - (k) * R)
#define VRAM(k) (m->gpu_va + (uint64_t) (k) * R * vram_pitch)
#define SYSOFF(k) ((uint64_t) (k) * R * sys_pitch)
#define SYSLEN(k) ((uint64_t) (ROWS(k) - 1u) * sys_pitch + row_bytes)
    if (!to_vram) {
        if (!(v[0] = push_copy_2d(rm, ce->stage[0].gpu, VRAM(0), sys_pitch, vram_pitch, row_bytes, ROWS(0))))
            return NV_ERR_INVALID_STATE;
        for (uint32_t k = 0; k < chunks && st == NV_OK; k++) {
            if (k + 1 < chunks && !(v[(k + 1) & 1] = push_copy_2d(rm, ce->stage[(k + 1) & 1].gpu, VRAM(k + 1), sys_pitch,
                                                                  vram_pitch, row_bytes, ROWS(k + 1))))
                return NV_ERR_INVALID_STATE;
            if ((st = wait_timeline(rm, v[k & 1])) != NV_OK)
                break;
            if (row_bytes == sys_pitch)   /* the rows are the whole stretch: one copy */
                st = sys_copy(rm, cookie, SYSOFF(k), &ce->stage[k & 1], SYSLEN(k), 0);
            else                          /* the bytes between rows are not the plane's: row by row */
                for (uint32_t r = 0; r < ROWS(k) && st == NV_OK; r++) {
                    struct nvga_ce_buf b = ce->stage[k & 1];
                    b.cpu += (uint64_t) r * sys_pitch;
                    st = sys_copy(rm, cookie, SYSOFF(k) + (uint64_t) r * sys_pitch, &b, row_bytes, 0);
                }
        }
        if (st != NV_OK && ce->state == NVGA_CE_READY && ce->submitted)
            wait_timeline(rm, ce->submitted);
        return st;
    }
    for (uint32_t k = 0; k < chunks; k++) {
        if (v[k & 1] && (st = wait_timeline(rm, v[k & 1])) != NV_OK)
            return st;
        if ((st = sys_copy(rm, cookie, SYSOFF(k), &ce->stage[k & 1], SYSLEN(k), 1)) != NV_OK)
            break;
        if (!(v[k & 1] = push_copy_2d(rm, VRAM(k), ce->stage[k & 1].gpu, vram_pitch, sys_pitch, row_bytes, ROWS(k))))
            return NV_ERR_INVALID_STATE;
    }
#undef ROWS
#undef VRAM
#undef SYSOFF
#undef SYSLEN
    uint32_t w = ce->submitted ? wait_timeline(rm, ce->submitted) : NV_OK;
    return st != NV_OK ? st : w;
}

static uint32_t nvga_ce_copy_rows_u(struct nvga_rm *rm, struct nvga_rm_mem *m, uint64_t cookie, uint32_t sys_pitch, uint32_t vram_pitch,
                           uint32_t row_bytes, uint32_t rows, int to_vram)
{
    struct nvga_ce *ce = &rm->ce;
    const int forced = ce->mode == NVGA_COPY_CE;
    if (ce->state == NVGA_CE_OFF)
        nvga_ce_start(rm);
    if (ce->state != NVGA_CE_READY)
        return forced ? (ce->init_status ? ce->init_status : NV_ERR_NOT_SUPPORTED) : NVGA_CE_USE_BAR1;
    if (!rows || !row_bytes || row_bytes > sys_pitch || row_bytes > vram_pitch || sys_pitch > ce->stage_bytes)
        return forced ? NV_ERR_INVALID_ARGUMENT : NVGA_CE_USE_BAR1;
    uint32_t st = vram_va(rm, m);
    if (st != NV_OK)
        return forced ? st : NVGA_CE_USE_BAR1;
    const uint64_t t0 = now(rm);
    st = pipeline_rows(rm, m, cookie, sys_pitch, vram_pitch, row_bytes, rows, to_vram);
    if (st == NV_OK) {
        ce->st.ce_bytes += (uint64_t) row_bytes * rows;
        ce->st.ce_ns += now(rm) - t0;
        ce->st.ce_copies++;
        return NV_OK;
    }
    if (ce->state != NVGA_CE_READY && !forced)
        return NVGA_CE_USE_BAR1;
    return st;
}

/* ---- P7: WindowServer's legacy blits (nvga_rm_blit) ----
 * One line is one LAUNCH_DMA, non-pipelined, so each waits for the one before: lines that overlap are copied in the
 * order memmove would use, and a line whose source and destination overlap goes through stage[0]. A fill line is UVM's
 * memset_{1,2,4} (uvm_hopper_ce.c: SET_REMAP_CONST_B, SET_REMAP_COMPONENTS DST_X = CONST_B, one component of bpp bytes,
 * LINE_LENGTH_IN in pixels, REMAP_ENABLE). Lines are batched into pushes of at most NVGA_CE_BLIT_WORDS method words. */
#define NVGA_CE_BLIT_WORDS 8000u

static uint32_t launch_flags(int remap, uint32_t plc)
{
    return DRF_DEF(C7B5, _LAUNCH_DMA, _DATA_TRANSFER_TYPE, _NON_PIPELINED) |
           DRF_DEF(C7B5, _LAUNCH_DMA, _FLUSH_ENABLE, _TRUE) | DRF_DEF(C7B5, _LAUNCH_DMA, _FLUSH_TYPE, _SYS) |
           DRF_DEF(C7B5, _LAUNCH_DMA, _SEMAPHORE_TYPE, _NONE) | DRF_DEF(C7B5, _LAUNCH_DMA, _INTERRUPT_TYPE, _NONE) |
           DRF_DEF(C7B5, _LAUNCH_DMA, _SRC_MEMORY_LAYOUT, _PITCH) |
           DRF_DEF(C7B5, _LAUNCH_DMA, _DST_MEMORY_LAYOUT, _PITCH) |
           DRF_DEF(C7B5, _LAUNCH_DMA, _MULTI_LINE_ENABLE, _FALSE) |
           (remap ? DRF_DEF(C7B5, _LAUNCH_DMA, _REMAP_ENABLE, _TRUE) : DRF_DEF(C7B5, _LAUNCH_DMA, _REMAP_ENABLE, _FALSE)) |
           DRF_DEF(C7B5, _LAUNCH_DMA, _SRC_TYPE, _VIRTUAL) | DRF_DEF(C7B5, _LAUNCH_DMA, _DST_TYPE, _VIRTUAL) | plc;
}

static uint32_t put_copy(volatile uint32_t *p, uint32_t n, uint64_t dst, uint64_t src, uint32_t bytes, uint32_t plc)
{
    p[n++] = hdr(NVA06F_SUBCHANNEL_COPY_ENGINE, NVC7B5_OFFSET_IN_UPPER, 4);
    p[n++] = hi32(src);
    p[n++] = lo32(src);
    p[n++] = hi32(dst);
    p[n++] = lo32(dst);
    p[n++] = hdr(NVA06F_SUBCHANNEL_COPY_ENGINE, NVC7B5_LINE_LENGTH_IN, 1);
    p[n++] = bytes;
    p[n++] = hdr(NVA06F_SUBCHANNEL_COPY_ENGINE, NVC7B5_LAUNCH_DMA, 1);
    p[n++] = launch_flags(0, plc);
    return n;
}

static uint32_t put_fill(volatile uint32_t *p, uint32_t n, uint64_t dst, uint32_t pixels, uint32_t plc)
{
    p[n++] = hdr(NVA06F_SUBCHANNEL_COPY_ENGINE, NVC7B5_OFFSET_OUT_UPPER, 2);
    p[n++] = hi32(dst);
    p[n++] = lo32(dst);
    p[n++] = hdr(NVA06F_SUBCHANNEL_COPY_ENGINE, NVC7B5_LINE_LENGTH_IN, 1);
    p[n++] = pixels;
    p[n++] = hdr(NVA06F_SUBCHANNEL_COPY_ENGINE, NVC7B5_LAUNCH_DMA, 1);
    p[n++] = launch_flags(1, plc);
    return n;
}

static uint32_t nvga_ce_blit_u(struct nvga_rm *rm, struct nvga_rm_mem *d, struct nvga_rm_mem *s, const struct nvga_rm_blit *b)
{
    struct nvga_ce *ce = &rm->ce;
    const int forced = ce->mode == NVGA_COPY_CE;
    if (ce->state == NVGA_CE_OFF)
        nvga_ce_start(rm);
    if (ce->state != NVGA_CE_READY)
        return forced ? (ce->init_status ? ce->init_status : NV_ERR_NOT_SUPPORTED) : NVGA_CE_USE_BAR1;
    uint32_t st = vram_va(rm, d);
    if (st == NV_OK && s && s != d)
        st = vram_va(rm, s);
    if (st != NV_OK)
        return forced ? st : NVGA_CE_USE_BAR1;
    const uint64_t dbase = d->gpu_va + b->dst_off, sbase = s ? s->gpu_va + b->src_off : 0;
    /* the same memory, overlapping: from the last line up when the destination is after the source (memmove) */
    const int up = s == d && b->dst_off > b->src_off;
    /* a line overlaps itself when source and destination are the same line's bytes shifted by less than a line */
    const uint64_t shift = s != d ? ~0ull : b->dst_off > b->src_off ? b->dst_off - b->src_off : b->src_off - b->dst_off;
    const int via_stage = s == d && shift < b->width_bytes && b->width_bytes <= ce->stage_bytes;
    if (s == d && shift < b->width_bytes && !via_stage)
        return NV_ERR_INVALID_ARGUMENT;
    const uint32_t per_line = !s ? 7u : via_stage ? 18u : 9u;
    const int overlapping = s == d;   /* redoing a partly done in-place copy through BAR1 would read moved lines */
    const uint64_t t0 = now(rm);
    uint64_t done_pushes = 0;
    for (uint32_t first = 0; first < b->lines;) {
        uint32_t k = (NVGA_CE_BLIT_WORDS - 8u) / per_line;
        if (k > b->lines - first)
            k = b->lines - first;
        volatile uint32_t *p = push_begin(rm, (s ? 0u : 5u) + k * per_line + 8u);
        if (!p) {
            st = NV_ERR_INVALID_STATE;
            break;
        }
        uint32_t n = 0;
        if (!s) {
            const uint32_t size = b->bpp == 4 ? NVC7B5_SET_REMAP_COMPONENTS_COMPONENT_SIZE_FOUR
                                : b->bpp == 2 ? NVC7B5_SET_REMAP_COMPONENTS_COMPONENT_SIZE_TWO
                                              : NVC7B5_SET_REMAP_COMPONENTS_COMPONENT_SIZE_ONE;
            p[n++] = hdr(NVA06F_SUBCHANNEL_COPY_ENGINE, NVC7B5_SET_REMAP_CONST_B, 2);
            p[n++] = b->fill;
            p[n++] = DRF_DEF(C7B5, _SET_REMAP_COMPONENTS, _DST_X, _CONST_B) |
                     DRF_NUM(C7B5, _SET_REMAP_COMPONENTS, _COMPONENT_SIZE, size) |
                     DRF_DEF(C7B5, _SET_REMAP_COMPONENTS, _NUM_DST_COMPONENTS, _ONE);
        }
        for (uint32_t i = 0; i < k; i++) {
            const uint32_t line = up ? b->lines - 1u - (first + i) : first + i;
            const uint64_t dl = dbase + (uint64_t) line * b->dst_pitch;
            if (!s)
                n = put_fill(p, n, dl, b->width_bytes / b->bpp, plc_off(ce));
            else if (via_stage) {
                n = put_copy(p, n, ce->stage[0].gpu, sbase + (uint64_t) line * b->src_pitch, b->width_bytes, plc_off(ce));
                n = put_copy(p, n, dl, ce->stage[0].gpu, b->width_bytes, plc_off(ce));
            } else
                n = put_copy(p, n, dl, sbase + (uint64_t) line * b->src_pitch, b->width_bytes, plc_off(ce));
        }
        if (!push_end(rm, p, n)) {
            st = NV_ERR_INVALID_STATE;
            break;
        }
        done_pushes++;
        first += k;
    }
    if (st == NV_OK)
        st = wait_timeline(rm, ce->submitted);
    if (st == NV_OK) {
        ce->st.blit_ce++;
        ce->st.blit_lines += b->lines;
        ce->st.ce_ns += now(rm) - t0;
        return NV_OK;
    }
    if (ce->state != NVGA_CE_READY && !forced && (!overlapping || !done_pushes))
        return NVGA_CE_USE_BAR1;
    return st;
}

/* ---- the callback self-test ---- */

static int index1_reached(struct nvga_rm *rm, uint32_t arg, uint64_t value, uint32_t *err)
{
    (void) arg; (void) err;
    __asm__ __volatile__("" ::: "memory");
    return *(volatile uint64_t *) (uintptr_t) (rm->ce.sem.cpu + rm->sem_stride) >= value;
}

static uint32_t nvga_ce_test_callback_u(struct nvga_rm *rm, uint64_t *ns)
{
    struct nvga_ce *ce = &rm->ce;
    uint32_t st = nvga_ce_start(rm);
    if (st != NV_OK)
        return st;
    if (!ce->h_semsurf)
        return NV_ERR_NOT_SUPPORTED;
    const uint64_t value = *(volatile uint64_t *) (uintptr_t) (ce->sem.cpu + rm->sem_stride) + 1;
    struct nvga_rm_waiter *w = 0;
    const uint32_t gen0 = __atomic_load_n(&rm->gen, __ATOMIC_ACQUIRE);
    if ((st = waiter_arm(rm, ce->h_semsurf, 1, value, &w)) != NV_OK)
        return st;
    const uint64_t t0 = now(rm);
    NV_SEMAPHORE_SURFACE_CTRL_SET_VALUE_PARAMS sv;
    nvga_zero(&sv, sizeof sv);
    sv.index = 1;
    sv.newValue = value;
    st = nvga_rm_control(rm, ce->h_semsurf, NV_SEMAPHORE_SURFACE_CTRL_CMD_SET_VALUE, &sv, sizeof sv);
    if (st == NV_OK) {
        /* SET_VALUE notifies in the caller's thread; give a deferred delivery 100 ms all the same */
        while (__atomic_load_n(&rm->gen, __ATOMIC_ACQUIRE) == gen0 && now(rm) - t0 < 100000000ull)
            rm->sys.sleep(rm->sys.ctx, &rm->gen, gen0, 1000000ull);
        *ns = now(rm) - t0;
        if (__atomic_load_n(&w->state, __ATOMIC_ACQUIRE) != W_FIRED || !index1_reached(rm, 0, value, 0))
            st = NV_ERR_TIMEOUT;
    }
    waiter_done(rm, w);
    return st;
}

/* ---- A1: the copy engine's own lock (nvga_rm_sys lock/unlock), taken by every public entry ---- */
uint32_t nvga_ce_start(struct nvga_rm *rm)
{
    CE_LOCK(rm);
    const uint32_t st = nvga_ce_start_u(rm);
    CE_UNLOCK(rm);
    return st;
}

void nvga_ce_set_mode(struct nvga_rm *rm, uint32_t mode)
{
    CE_LOCK(rm);
    nvga_ce_set_mode_u(rm, mode);
    CE_UNLOCK(rm);
}

void nvga_ce_close(struct nvga_rm *rm)
{
    CE_LOCK(rm);
    nvga_ce_close_u(rm);
    CE_UNLOCK(rm);
}

void nvga_ce_host_forget(struct nvga_rm *rm, uint64_t sys_cookie)
{
    CE_LOCK(rm);
    nvga_ce_host_forget_u(rm, sys_cookie);
    CE_UNLOCK(rm);
}

void nvga_ce_forget_mem(struct nvga_rm *rm, struct nvga_rm_mem *m)
{
    CE_LOCK(rm);
    nvga_ce_forget_mem_u(rm, m);
    CE_UNLOCK(rm);
}

uint32_t nvga_ce_copy(struct nvga_rm *rm, struct nvga_rm_mem *m, uint64_t cookie, uint64_t bytes, int to_vram)
{
    CE_LOCK(rm);
    const uint32_t st = nvga_ce_copy_u(rm, m, cookie, bytes, to_vram);
    CE_UNLOCK(rm);
    return st;
}

uint32_t nvga_ce_blit(struct nvga_rm *rm, struct nvga_rm_mem *d, struct nvga_rm_mem *s, const struct nvga_rm_blit *b)
{
    CE_LOCK(rm);
    const uint32_t st = nvga_ce_blit_u(rm, d, s, b);
    CE_UNLOCK(rm);
    return st;
}

uint32_t nvga_ce_test_callback(struct nvga_rm *rm, uint64_t *ns)
{
    CE_LOCK(rm);
    const uint32_t st = nvga_ce_test_callback_u(rm, ns);
    CE_UNLOCK(rm);
    return st;
}

uint32_t nvga_ce_copy_rows(struct nvga_rm *rm, struct nvga_rm_mem *m, uint64_t cookie, uint32_t sys_pitch, uint32_t vram_pitch,
                           uint32_t row_bytes, uint32_t rows, int to_vram)
{
    CE_LOCK(rm);
    const uint32_t st = nvga_ce_copy_rows_u(rm, m, cookie, sys_pitch, vram_pitch, row_bytes, rows, to_vram);
    CE_UNLOCK(rm);
    return st;
}
