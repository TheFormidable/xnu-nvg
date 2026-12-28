/* SPDX-License-Identifier: GPL-3.0-only
 * NVGA fase A3: the nvga core's backend on NVGRM. See nvga_rm.h. Every RM call goes through the RM ops NVGRM hands
 * out (rm_kernel_rmapi_op), in the caller's thread, the way NVKMS calls the RM (nvkms-rmapi-dgpu.c); the allocation
 * attributes follow NVKMS KAPI's offscreen video memory (nvkms-kapi.c, nvKmsKapiAllocateVideoMemory).
 */
#include "nvga_rm_int.h"

#include "rs_access.h"
#include "class/cl0000.h"
#include "class/cl0040.h"
#include "class/cl0080.h"
#include "class/cl2080.h"
#include "class/cl00da.h"
#include "ctrl/ctrl0000/ctrl0000client.h"
#include "ctrl/ctrl0000/ctrl0000gpu.h"
#include "ctrl/ctrl0000/ctrl0000unix.h"
#include "ctrl/ctrl00da.h"
#include "ctrl/ctrl2080/ctrl2080fb.h"

_Static_assert(sizeof(nvidia_modeset_rm_ops_t) <= sizeof(((struct nvga_rm *)0)->rm_ops), "rm_ops storage");

#ifndef NVGA_RM_VERSION
#error "NVGA_RM_VERSION must come from the selected OGKM version.mk"
#endif

static struct nvga_rm_mem *mem_of(struct nvga_rm *rm, uint32_t h)
{
    for (uint32_t i = 0; i < rm->mem_hw; i++)
        if (h && rm->mem[i].handle == h)
            return &rm->mem[i];
    return 0;
}

/* a free slot of mem[]: below the high-water mark, else the next one (the mark grows when the slot is filled) */
static struct nvga_rm_mem *mem_take(struct nvga_rm *rm)
{
    for (uint32_t i = 0; i < rm->mem_hw; i++)
        if (!rm->mem[i].handle)
            return &rm->mem[i];
    if (rm->mem_hw < NVGA_RM_MAX_MEM)
        return &rm->mem[rm->mem_hw++];
    return 0;
}

/* ---- the nvga_backend entries ---- */

static uint32_t be_vram_alloc(void *ctx, uint64_t bytes, uint32_t layout, uint32_t *rm_memory, uint64_t *granted)
{
    struct nvga_rm *rm = ctx;
    struct nvga_rm_mem *slot = mem_take(rm);
    if (!slot)
        return NV_ERR_INSUFFICIENT_RESOURCES;
    if (layout != NVGA_LAYOUT_PITCH)
        return NV_ERR_NOT_SUPPORTED;                 /* NVGA-D6: v1 shares pitch-linear only */
    NV_MEMORY_ALLOCATION_PARAMS p;
    nvga_zero(&p, sizeof p);
    p.owner = NVGA_RM_HEAP_OWNER;
    p.type = NVOS32_TYPE_IMAGE;
    p.flags = NVOS32_ALLOC_FLAGS_NO_SCANOUT | NVOS32_ALLOC_FLAGS_FORCE_MEM_GROWS_UP;
    p.size = (bytes + 0xffffull) & ~0xffffull;
    /* 64 KiB pages, never 2 MiB: the size is rounded to 64 KiB only, and an importer's driver reserves exactly that much
     * VA. With the default page size the RM gave a large plane 2 MiB pages, and a mapping at a 2 MiB-aligned VA then ran
     * past the reservation (K1 12-dic, mediaanalysisd, 1920x1080 BGRA8 = 0x7f0000: "vaHi <= pMemBlock->end",
     * gpu_vaspace.c:1801; 11 of 27 mappings refused, exactly the 2 MiB-aligned ones). */
    p.attr = DRF_DEF(OS32, _ATTR, _FORMAT, _PITCH) | DRF_DEF(OS32, _ATTR, _LOCATION, _VIDMEM) |
             DRF_DEF(OS32, _ATTR, _PHYSICALITY, _NONCONTIGUOUS) | DRF_DEF(OS32, _ATTR, _PAGE_SIZE, _BIG);
    p.attr2 = DRF_DEF(OS32, _ATTR2, _GPU_CACHEABLE, _NO);
    uint32_t h, st, tries = 0;
    do {
        h = nvga_new_handle(rm);
        st = nvga_rm_alloc(rm, rm->h_device, h, NV01_MEMORY_LOCAL_USER, &p);
    } while (nvga_handle_taken(st, &tries));
    rm->last_status = st;
    if (st != NV_OK) {
        nvga_lg(rm, "vram_alloc failed", bytes, st);
        return st;
    }
    slot->handle = h;
    slot->bytes = p.size;
    *rm_memory = h;
    *granted = p.size;
    return NV_OK;
}

/* Another kernel client's video memory taken into NVGA's table (A5: the scanout memory NVKMS KAPI allocated for
 * NVGFramebuffer): a kernel client may DUP any client's object (rs_client.c), under NVGA's device, so that share,
 * export, copy and vram_free treat it as NVGA's own. The source keeps its own handle; the RM frees the memory when the
 * last handle goes. */
uint32_t nvga_rm_adopt(struct nvga_rm *rm, uint32_t h_client_src, uint32_t h_src, uint64_t bytes, uint32_t *handle)
{
    struct nvga_rm_mem *slot = mem_take(rm);
    if (!slot)
        return NV_ERR_INSUFFICIENT_RESOURCES;
    nvidia_kernel_rmapi_ops_t d;
    nvga_zero(&d, sizeof d);
    d.op = NV04_DUP_OBJECT;
    d.params.dupObject.hClient = rm->h_client;
    d.params.dupObject.hParent = rm->h_device;
    d.params.dupObject.hClientSrc = h_client_src;
    d.params.dupObject.hObjectSrc = h_src;
    uint32_t tries = 0;
    do {
        d.params.dupObject.hObject = nvga_new_handle(rm);
        nvga_call(rm, &d);
    } while (nvga_handle_taken(d.params.dupObject.status, &tries));
    rm->last_status = d.params.dupObject.status;
    if (d.params.dupObject.status != NV_OK) {
        nvga_lg(rm, "adopt (dup) failed", ((uint64_t) h_client_src << 32) | h_src, d.params.dupObject.status);
        return d.params.dupObject.status;
    }
    slot->handle = d.params.dupObject.hObject;
    slot->bytes = bytes;
    *handle = slot->handle;
    return NV_OK;
}

static void be_vram_free(void *ctx, uint32_t rm_memory)
{
    struct nvga_rm *rm = ctx;
    struct nvga_rm_mem *m = mem_of(rm, rm_memory);
    if (!m) {
        nvga_lg(rm, "vram_free of an unknown handle", rm_memory, 0);
        return;
    }
    nvga_ce_forget_mem(rm, m);                       /* its copy-engine mapping goes first */
    uint32_t st = nvga_rm_free(rm, rm->h_device, rm_memory);
    if (st != NV_OK)
        nvga_lg(rm, "vram_free failed", rm_memory, st);   /* the slot is kept: the object may still exist */
    else
        m->handle = 0, m->bytes = 0;
}

static uint32_t be_share(void *ctx, uint32_t rm_memory, uint32_t client, int grant)
{
    struct nvga_rm *rm = ctx;
    if (!mem_of(rm, rm_memory))
        return NV_ERR_INVALID_OBJECT_HANDLE;
    nvidia_kernel_rmapi_ops_t o;
    nvga_zero(&o, sizeof o);
    o.op = NV04_SHARE;
    o.params.share.hClient = rm->h_client;
    o.params.share.hObject = rm_memory;
    o.params.share.sharePolicy.target = client;
    o.params.share.sharePolicy.type = RS_SHARE_TYPE_CLIENT;
    /* COMPOSE: without it the RM replaces the object's whole share list (rs_client.c, clientShareResource), so a grant or
     * a revoke for one process took away every other one's right to dup the plane. K1 24H241 18:46: WindowServer's second
     * import of surfaces it shares with other processes answered 0x1b, and those surfaces went to the CPU route. */
    o.params.share.sharePolicy.action = RS_SHARE_ACTION_FLAG_COMPOSE | (grant ? 0 : RS_SHARE_ACTION_FLAG_REVOKE);
    RS_ACCESS_MASK_ADD(&o.params.share.sharePolicy.accessMask, RS_ACCESS_DUP_OBJECT);
    nvga_call(rm, &o);
    /* a revoke for a client that already went away (its process exited first) finds no share policy target: the RM
     * dropped the right with the client, nothing is left to take back (K1 14-dic: "revoke failed 0x33" at app exit) */
    if (!grant && o.params.share.status == NV_ERR_INVALID_OBJECT_HANDLE)
        o.params.share.status = NV_OK;
    rm->last_status = o.params.share.status;
    if (o.params.share.status != NV_OK)
        nvga_lg(rm, grant ? "share failed" : "revoke failed", rm_memory, o.params.share.status);
    return o.params.share.status;
}

static int be_client_of_task(void *ctx, uint32_t client, uint64_t task)
{
    struct nvga_rm *rm = ctx;
    int conn = -1;
    void *owner = 0;
    unsigned int pid = 0;
    if (!rm->ptrs.client_owner || rm->ptrs.client_owner(client, &conn, &owner, &pid) != 0)
        return 0;                                    /* unknown, or more clients than NVGRM tracks: not proven */
    return (uint64_t) (uintptr_t) owner == task;
}

static int be_fd_of_task(void *ctx, int32_t fd, uint64_t task)
{
    struct nvga_rm *rm = ctx;
    void *owner = 0;
    unsigned int pid = 0;
    if (!rm->ptrs.conn_owner || rm->ptrs.conn_owner(fd, &owner, &pid) != 0)
        return 0;
    return (uint64_t) (uintptr_t) owner == task;
}

/* NVKMS KAPI's ExportMemory (nvkms-kapi.c), from NVGA's client: the RM exports the memory (RmExportObject) into the
 * control connection `fd` (NVGRM's nv_get_file_private: the RMT connection with that index, which must be a control
 * connection and not hold an export yet). The process then imports it into its own client with
 * NV0000_CTRL_CMD_OS_UNIX_IMPORT_OBJECT_FROM_FD; the export handle goes when that connection closes
 * (rm_cleanup_file_private). The core checked first that the connection is the caller's (fd_of_task). */
static uint32_t be_export_fd(void *ctx, uint32_t rm_memory, int32_t fd)
{
    struct nvga_rm *rm = ctx;
    if (!mem_of(rm, rm_memory) || fd < 0)
        return NV_ERR_INVALID_ARGUMENT;
    NV0000_CTRL_OS_UNIX_EXPORT_OBJECT_TO_FD_PARAMS p;
    nvga_zero(&p, sizeof p);
    p.fd = fd;
    p.object.type = NV0000_CTRL_OS_UNIX_EXPORT_OBJECT_TYPE_RM;
    p.object.data.rmObject.hDevice = rm->h_device;
    p.object.data.rmObject.hParent = rm->h_device;
    p.object.data.rmObject.hObject = rm_memory;
    uint32_t st = nvga_rm_control(rm, rm->h_client, NV0000_CTRL_CMD_OS_UNIX_EXPORT_OBJECT_TO_FD, &p, sizeof p);
    rm->last_status = st;
    if (st != NV_OK)
        nvga_lg(rm, "export to fd failed", ((uint64_t) (uint32_t) fd << 32) | rm_memory, st);
    return st;
}

/* A3: page-on/off through short-lived BAR1 windows, the CPU copying (1.3 GB/s write, 9 MiB/s read on the RTX 5050:
 * NVGA-A3-rm.md §7). */
static uint32_t bar1_copy(struct nvga_rm *rm, uint32_t rm_memory, uint64_t sys_cookie, uint64_t bytes, int to_vram)
{
    for (uint64_t off = 0; off < bytes; off += NVGA_RM_CHUNK) {
        uint64_t n = bytes - off < NVGA_RM_CHUNK ? bytes - off : NVGA_RM_CHUNK;
        nvidia_kernel_rmapi_ops_t o;
        nvga_zero(&o, sizeof o);
        o.op = NV04_MAP_MEMORY;
        o.params.mapMemory.hClient = rm->h_client;
        o.params.mapMemory.hDevice = rm->h_subdevice;
        o.params.mapMemory.hMemory = rm_memory;
        o.params.mapMemory.offset = off;
        o.params.mapMemory.length = n;
        o.params.mapMemory.flags = DRF_DEF(OS33, _FLAGS, _ACCESS, _READ_WRITE);
        nvga_call(rm, &o);
        if (o.params.mapMemory.status != NV_OK) {
            rm->last_status = o.params.mapMemory.status;
            nvga_lg(rm, "BAR1 map failed", off, o.params.mapMemory.status);
            return o.params.mapMemory.status;
        }
        volatile void *va = NvP64_VALUE(o.params.mapMemory.pLinearAddress);
        const int in = nvga_pm_enter(rm);   /* a suspend waits for the CPU's copy: VRAM written now is saved */
        uint32_t cst = rm->sys.copy(rm->sys.ctx, sys_cookie, off, va, n, to_vram);
        if (in)
            rm->ptrs.pm_leave();
        nvidia_kernel_rmapi_ops_t u;
        nvga_zero(&u, sizeof u);
        u.op = NV04_UNMAP_MEMORY;
        u.params.unmapMemory.hClient = rm->h_client;
        u.params.unmapMemory.hDevice = rm->h_subdevice;
        u.params.unmapMemory.hMemory = rm_memory;
        u.params.unmapMemory.pLinearAddress = o.params.mapMemory.pLinearAddress;
        nvga_call(rm, &u);
        if (u.params.unmapMemory.status != NV_OK)
            nvga_lg(rm, "BAR1 unmap failed", off, u.params.unmapMemory.status);
        if (cst)
            return NV_ERR_OPERATING_SYSTEM;
    }
    return NV_OK;
}

/* A4 (D-A12): the copy engine first (nvga_ce.c), BAR1 when it is not up or in mode NVGA_COPY_BAR1. */
static uint32_t be_copy(void *ctx, uint32_t rm_memory, uint64_t sys_cookie, uint64_t bytes, int to_vram)
{
    struct nvga_rm *rm = ctx;
    struct nvga_rm_mem *m = mem_of(rm, rm_memory);
    if (!m || bytes > m->bytes || !rm->sys.copy)
        return NV_ERR_INVALID_ARGUMENT;
    if (rm->ce.mode != NVGA_COPY_BAR1) {
        uint32_t st = nvga_ce_copy(rm, m, sys_cookie, bytes, to_vram);
        if (st != NVGA_CE_USE_BAR1)
            return st;
    }
    const uint64_t t0 = rm->sys.now_ns ? rm->sys.now_ns(rm->sys.ctx) : 0;
    uint32_t st = bar1_copy(rm, rm_memory, sys_cookie, bytes, to_vram);
    if (st == NV_OK) {
        rm->ce.st.bar1_bytes += bytes;
        rm->ce.st.bar1_ns += (rm->sys.now_ns ? rm->sys.now_ns(rm->sys.ctx) : 0) - t0;
        rm->ce.st.bar1_copies++;
    }
    return st;
}

/* 0.6.43: page-on/off of a plane whose video memory has the driver's rows (core desc.vram_pitch): the copy engine with
 * a multi-line copy, or BAR1 windows of whole rows, each row copied apart. */
static uint32_t bar1_window(struct nvga_rm *rm, uint32_t h, uint64_t bytes, uint64_t off, uint64_t len,
                            volatile uint8_t **va, NvP64 *linear);
static void bar1_unwindow(struct nvga_rm *rm, uint32_t h, NvP64 linear);
static uint32_t bar1_copy_rows(struct nvga_rm *rm, struct nvga_rm_mem *m, uint64_t sys_cookie, uint32_t sys_pitch,
                               uint32_t vram_pitch, uint32_t row_bytes, uint32_t rows, int to_vram)
{
    uint32_t per = (uint32_t) (NVGA_RM_CHUNK / vram_pitch);
    if (!per)
        per = 1;
    for (uint32_t first = 0; first < rows; first += per) {
        const uint32_t k = rows - first < per ? rows - first : per;
        volatile uint8_t *va = 0;
        NvP64 linear = 0;
        uint32_t st = bar1_window(rm, m->handle, m->bytes, (uint64_t) first * vram_pitch,
                                  (uint64_t) (k - 1u) * vram_pitch + row_bytes, &va, &linear);
        if (st != NV_OK)
            return st;
        uint32_t cst = 0;
        const int in = nvga_pm_enter(rm);
        for (uint32_t r = 0; r < k && !cst; r++)
            cst = rm->sys.copy(rm->sys.ctx, sys_cookie, (uint64_t) (first + r) * sys_pitch, va + (uint64_t) r * vram_pitch,
                               row_bytes, to_vram);
        if (in)
            rm->ptrs.pm_leave();
        bar1_unwindow(rm, m->handle, linear);
        if (cst)
            return NV_ERR_OPERATING_SYSTEM;
    }
    return NV_OK;
}

static uint32_t be_copy_rows(void *ctx, uint32_t rm_memory, uint64_t sys_cookie, uint32_t sys_pitch, uint32_t vram_pitch,
                             uint32_t row_bytes, uint32_t rows, int to_vram)
{
    struct nvga_rm *rm = ctx;
    struct nvga_rm_mem *m = mem_of(rm, rm_memory);
    if (!m || !rm->sys.copy || !rows || !row_bytes || row_bytes > sys_pitch || row_bytes > vram_pitch ||
        (uint64_t) (rows - 1u) * vram_pitch + row_bytes > m->bytes)
        return NV_ERR_INVALID_ARGUMENT;
    const uint64_t bytes = (uint64_t) row_bytes * rows;
    if (rm->ce.mode != NVGA_COPY_BAR1) {
        uint32_t st = nvga_ce_copy_rows(rm, m, sys_cookie, sys_pitch, vram_pitch, row_bytes, rows, to_vram);
        if (st != NVGA_CE_USE_BAR1)
            return st;
    }
    const uint64_t t0 = rm->sys.now_ns ? rm->sys.now_ns(rm->sys.ctx) : 0;
    uint32_t st = bar1_copy_rows(rm, m, sys_cookie, sys_pitch, vram_pitch, row_bytes, rows, to_vram);
    if (st == NV_OK) {
        rm->ce.st.bar1_bytes += bytes;
        rm->ce.st.bar1_ns += (rm->sys.now_ns ? rm->sys.now_ns(rm->sys.ctx) : 0) - t0;
        rm->ce.st.bar1_copies++;
    }
    return st;
}

/* Kernel mapping of the page that holds byte `at` of memory h (allocated under the device), as KAPI maps semaphore
 * memory (nvRmApiMapMemory on the device, flags 0). */
static uint32_t map_page(struct nvga_rm *rm, uint32_t h, uint64_t at, uint64_t *map, uint32_t *off)
{
    nvidia_kernel_rmapi_ops_t o;
    nvga_zero(&o, sizeof o);
    o.op = NV04_MAP_MEMORY;
    o.params.mapMemory.hClient = rm->h_client;
    o.params.mapMemory.hDevice = rm->h_device;
    o.params.mapMemory.hMemory = h;
    o.params.mapMemory.offset = at & ~0xfffull;
    o.params.mapMemory.length = 0x1000;
    nvga_call(rm, &o);
    if (o.params.mapMemory.status != NV_OK)
        return o.params.mapMemory.status;
    *map = (uint64_t) (uintptr_t) NvP64_VALUE(o.params.mapMemory.pLinearAddress);
    *off = (uint32_t) (at & 0xfffull);
    return NV_OK;
}

static void unmap_page(struct nvga_rm *rm, uint32_t h, uint64_t map)
{
    nvidia_kernel_rmapi_ops_t u;
    nvga_zero(&u, sizeof u);
    u.op = NV04_UNMAP_MEMORY;
    u.params.unmapMemory.hClient = rm->h_client;
    u.params.unmapMemory.hDevice = rm->h_device;
    u.params.unmapMemory.hMemory = h;
    u.params.unmapMemory.pLinearAddress = NV_PTR_TO_NvP64((void *) (uintptr_t) map);
    nvga_call(rm, &u);
    if (u.params.unmapMemory.status != NV_OK)
        nvga_lg(rm, "semaphore unmap failed", h, u.params.unmapMemory.status);
}

static void sem_release(struct nvga_rm *rm, struct nvga_rm_sem *e)
{
    if (e->max_map)
        unmap_page(rm, e->h_max, e->max_map);
    if (e->map)
        unmap_page(rm, e->h_mem, e->map);
    /* REF_MEMORY duplicated the memories under the device (nvKmsKapiFreeSemaphoreSurface frees them there) */
    if (e->h_max && e->h_max != e->h_mem)
        nvga_rm_free(rm, rm->h_device, e->h_max);
    if (e->h_mem)
        nvga_rm_free(rm, rm->h_device, e->h_mem);
    if (e->h_surface) {
        nvga_rm_waiters_drop(rm, e->h_surface, 0);
        nvga_rm_free(rm, rm->h_subdevice, e->h_surface);
        nvga_rm_waiters_drop(rm, e->h_surface, 1);
    }
    nvga_zero(e, sizeof *e);
}

static struct nvga_rm_sem *sem_slot(struct nvga_rm *rm, uint32_t *slot)
{
    for (uint32_t i = 0; i < rm->sem_hw; i++)
        if (!rm->sem[i].h_surface) {
            *slot = i;
            return &rm->sem[i];
        }
    if (rm->sem_hw < NVGA_RM_MAX_SEM) {
        *slot = rm->sem_hw;
        return &rm->sem[rm->sem_hw++];
    }
    return 0;
}

/* A live entry for the same semaphore: same index, and a memory the RM says is a duplicate of `h_mem` (both
 * REF_MEMORY duplicates of one semaphore surface share its memory descriptor, memIsDuplicate). Handles are not
 * compared: the writer may free its object and reuse the handle for another surface while a hold still has the old. */
static struct nvga_rm_sem *sem_same(struct nvga_rm *rm, const struct nvga_rm_sem *e, uint32_t index)
{
    for (uint32_t i = 0; i < rm->sem_hw; i++) {
        struct nvga_rm_sem *o = &rm->sem[i];
        if (o == e || !o->refs || o->index != index || !o->h_mem)
            continue;
        NV0000_CTRL_CLIENT_OBJECTS_ARE_DUPLICATES_PARAMS q;
        nvga_zero(&q, sizeof q);
        q.hObject1 = o->h_mem;
        q.hObject2 = e->h_mem;
        if (nvga_rm_control(rm, rm->h_client, NV0000_CTRL_CMD_CLIENT_OBJECTS_ARE_DUPLICATES, &q, sizeof q) == NV_OK &&
            q.bDuplicates)
            return o;
    }
    return 0;
}

/* e->h_surface is a semaphore surface in NVGA's client, under its subdevice: reference its memory and map the page of
 * semaphore `index` (nvKmsKapiImportSemaphoreSurface). If a live entry already holds that semaphore, the new handles
 * go and the entry gains a reference, so one timeline and index keep one sem_ref. On failure everything is undone
 * and the slot is free again. */
static uint32_t sem_attach(struct nvga_rm *rm, struct nvga_rm_sem *e, uint32_t slot, uint32_t index, uint32_t *sem_ref)
{
    NV_SEMAPHORE_SURFACE_CTRL_REF_MEMORY_PARAMS ref;
    nvga_zero(&ref, sizeof ref);
    uint32_t st = nvga_rm_control(rm, e->h_surface, NV_SEMAPHORE_SURFACE_CTRL_CMD_REF_MEMORY, &ref, sizeof ref);
    if (st == NV_OK) {
        e->h_mem = ref.hSemaphoreMem;
        e->h_max = ref.hMaxSubmittedMem;
        struct nvga_rm_sem *o = sem_same(rm, e, index);
        if (o) {
            sem_release(rm, e);
            o->refs++;
            *sem_ref = (uint32_t) (o - rm->sem) + 1;
            return NV_OK;
        }
        uint64_t at = (uint64_t) index * rm->sem_stride;
        st = map_page(rm, e->h_mem, at, &e->map, &e->off);
        if (st == NV_OK && e->h_max)
            st = map_page(rm, e->h_max, at + rm->sem_max_off, &e->max_map, &e->max_off);
    }
    if (st != NV_OK) {
        rm->last_status = st;
        nvga_lg(rm, "semaphore surface ref/map failed", e->h_surface, st);
        sem_release(rm, e);
        return st;
    }
    e->index = index;
    e->refs = 1;
    *sem_ref = slot + 1;
    return NV_OK;
}

static uint32_t be_sem_ref(void *ctx, uint32_t client, uint32_t object, uint32_t index, uint32_t *sem_ref)
{
    struct nvga_rm *rm = ctx;
    if (!rm->sem_stride)
        return NV_ERR_NOT_SUPPORTED;                 /* the RM reported no semaphore-surface layout */
    uint32_t slot = 0;
    struct nvga_rm_sem *e = sem_slot(rm, &slot);
    if (!e)
        return NV_ERR_INSUFFICIENT_RESOURCES;

    nvidia_kernel_rmapi_ops_t d;                     /* a kernel client may DUP any client's object (rs_client.c) */
    nvga_zero(&d, sizeof d);
    d.op = NV04_DUP_OBJECT;
    d.params.dupObject.hClient = rm->h_client;
    d.params.dupObject.hParent = rm->h_subdevice;
    d.params.dupObject.hClientSrc = client;
    d.params.dupObject.hObjectSrc = object;
    uint32_t tries = 0;
    do {
        d.params.dupObject.hObject = nvga_new_handle(rm);
        nvga_call(rm, &d);
    } while (nvga_handle_taken(d.params.dupObject.status, &tries));
    uint32_t st = d.params.dupObject.status;
    if (st != NV_OK) {
        rm->last_status = st;
        nvga_lg(rm, "semaphore surface dup failed", ((uint64_t) client << 32) | object, st);
        return st;
    }
    e->h_surface = d.params.dupObject.hObject;
    return sem_attach(rm, e, slot, index, sem_ref);
}

/* NVGA_HOLD_ARM_FD: the writer exported its timeline to RMT connection `fd`; import that object under NVGA's
 * subdevice (the parent of a semaphore surface), and keep it only if it is one. */
static uint32_t be_sem_ref_fd(void *ctx, int32_t fd, uint32_t index, uint32_t *sem_ref)
{
    struct nvga_rm *rm = ctx;
    if (fd < 0)
        return NV_ERR_INVALID_ARGUMENT;
    if (!rm->sem_stride)
        return NV_ERR_NOT_SUPPORTED;
    uint32_t slot = 0;
    struct nvga_rm_sem *e = sem_slot(rm, &slot);
    if (!e)
        return NV_ERR_INSUFFICIENT_RESOURCES;

    NV0000_CTRL_OS_UNIX_IMPORT_OBJECT_FROM_FD_PARAMS imp;
    nvga_zero(&imp, sizeof imp);
    imp.fd = fd;
    imp.object.type = NV0000_CTRL_OS_UNIX_EXPORT_OBJECT_TYPE_RM;
    imp.object.data.rmObject.hDevice = rm->h_device;
    imp.object.data.rmObject.hParent = rm->h_subdevice;
    uint32_t st, tries = 0;
    do {
        imp.object.data.rmObject.hObject = nvga_new_handle(rm);
        st = nvga_rm_control(rm, rm->h_client, NV0000_CTRL_CMD_OS_UNIX_IMPORT_OBJECT_FROM_FD, &imp, sizeof imp);
    } while (nvga_handle_taken(st, &tries));
    if (st != NV_OK) {
        rm->last_status = st;
        nvga_lg(rm, "timeline import from fd failed", (uint32_t) fd, st);
        return st;
    }
    const uint32_t h = imp.object.data.rmObject.hObject;
    NV0000_CTRL_CLIENT_GET_HANDLE_INFO_PARAMS info;
    nvga_zero(&info, sizeof info);
    info.hObject = h;
    info.index = NV0000_CTRL_CMD_CLIENT_GET_HANDLE_INFO_INDEX_CLASSID;
    st = nvga_rm_control(rm, rm->h_client, NV0000_CTRL_CMD_CLIENT_GET_HANDLE_INFO, &info, sizeof info);
    if (st != NV_OK || info.data.iResult != NV_SEMAPHORE_SURFACE) {
        /* what the ICD exports for a timeline is still to be measured: the class it was goes to the log */
        nvga_lg(rm, "imported timeline is not a semaphore surface (class)", h, st != NV_OK ? st : info.data.iResult);
        if (st != NV_OK)
            rm->last_status = st;
        nvga_rm_free(rm, rm->h_subdevice, h);
        return st != NV_OK ? st : NVGA_ST_UNSUPPORTED;
    }
    e->h_surface = h;
    return sem_attach(rm, e, slot, index, sem_ref);
}

static uint32_t be_sem_read(void *ctx, uint32_t sem_ref, uint64_t *value)
{
    struct nvga_rm *rm = ctx;
    if (sem_ref == 0 || sem_ref > NVGA_RM_MAX_SEM || !rm->sem[sem_ref - 1].h_surface)
        return NV_ERR_INVALID_ARGUMENT;
    *value = nvga_sem_value(&rm->sem[sem_ref - 1]);
    return NV_OK;
}

/* A4 (D-A12): the core's hold wake-ups, once nvga_rm_sem_wakeups turned them on. Without sys.wake nobody would be
 * woken. Not offered: the core polls. */
static uint32_t be_sem_arm(void *ctx, uint32_t sem_ref, uint64_t value)
{
    struct nvga_rm *rm = ctx;
    if (!rm->sem_wakeups || !rm->sys.wake)
        return NV_ERR_NOT_SUPPORTED;
    return nvga_rm_sem_arm(rm, sem_ref, value);
}

void nvga_rm_sem_wakeups(struct nvga_rm *rm, int on)
{
    rm->sem_wakeups = on ? 1 : 0;
}

static void be_sem_disarm(void *ctx, uint32_t sem_ref, uint64_t value)
{
    nvga_rm_sem_disarm(ctx, sem_ref, value);
}

static void be_sem_unref(void *ctx, uint32_t sem_ref)
{
    struct nvga_rm *rm = ctx;
    if (sem_ref == 0 || sem_ref > NVGA_RM_MAX_SEM || !rm->sem[sem_ref - 1].h_surface)
        return;
    struct nvga_rm_sem *e = &rm->sem[sem_ref - 1];
    if (e->refs > 1) {
        e->refs--;                                   /* another hold still waits on this semaphore */
        return;
    }
    sem_release(rm, e);
}

/* P5 (kext/nvga_event.cpp): the family's events mirror a writer's semaphore past the hold that named it, so they keep
 * a reference of their own to the same entry, and give it back with nvga_rm_sem_unref (be->sem_unref without the
 * display layer of nvga_present_core.c, which counts only the holds' references). */
uint32_t nvga_rm_sem_retain(struct nvga_rm *rm, uint32_t sem_ref)
{
    if (sem_ref == 0 || sem_ref > NVGA_RM_MAX_SEM || !rm->sem[sem_ref - 1].h_surface)
        return NV_ERR_INVALID_ARGUMENT;
    rm->sem[sem_ref - 1].refs++;
    return NV_OK;
}

void nvga_rm_sem_unref(struct nvga_rm *rm, uint32_t sem_ref)
{
    be_sem_unref(rm, sem_ref);
}

static uint32_t be_flip(void *ctx, uint32_t head, uint32_t rm_memory, const struct nvga_plane_desc *d)
{
    (void) ctx; (void) head; (void) rm_memory; (void) d;
    return NV_ERR_NOT_SUPPORTED;                     /* A5, through NVGFramebuffer */
}
static uint64_t be_now(void *ctx)
{
    struct nvga_rm *rm = ctx;
    return rm->sys.now_ns ? rm->sys.now_ns(rm->sys.ctx) : 0;
}
static void be_log(void *ctx, const char *what, uint32_t surface, uint32_t plane, uint64_t a, uint64_t b)
{
    struct nvga_rm *rm = ctx;
    nvga_lg(rm, what, ((uint64_t) surface << 32) | plane, a);
    if (b) nvga_lg(rm, "  ... b", ((uint64_t) surface << 32) | plane, b);   /* 0.6.36: b was dropped */
}

/* ---- open / close ---- */

static int str_eq(const char *a, const char *b)
{
    while (*a && *a == *b) a++, b++;
    return *a == *b;
}

uint32_t nvga_rm_open(struct nvga_rm *rm, const struct nvg_rm_ptrs *ptrs, uint32_t domain, uint32_t bus,
                      uint32_t slot, uint32_t function, const struct nvga_rm_sys *sys)
{
    nvga_zero(rm, sizeof *rm);
    rm->ptrs = *ptrs;
    rm->sys = *sys;
    rm->next_handle = 1;
    if (ptrs->abi != NVG_RM_PTRS_ABI || !ptrs->get_rm_ops || !ptrs->version || !str_eq(ptrs->version, NVGA_RM_VERSION))
        return NV_ERR_NOT_SUPPORTED;
    nvidia_modeset_rm_ops_t *o = nvga_ops_of(rm);
    o->version_string = NVGA_RM_VERSION;
    if (ptrs->get_rm_ops(o) != NV_OK)
        return NV_ERR_NOT_SUPPORTED;
    nvidia_modeset_stack_ptr sp = 0;
    if (o->alloc_stack(&sp) != 0)
        return NV_ERR_NO_MEMORY;
    rm->sp = sp;

    static nv_gpu_info_t gpus[NV_MAX_GPUS];          /* large; one NVGA instance, open runs on the start thread */
    NvU32 n = o->enumerate_gpus(gpus);
    for (NvU32 i = 0; i < n; i++)
        if (gpus[i].pci_info.domain == domain && gpus[i].pci_info.bus == bus && gpus[i].pci_info.slot == slot &&
            gpus[i].pci_info.function == function)
            rm->gpu_id = gpus[i].gpu_id;
    if (!rm->gpu_id) {
        nvga_lg(rm, "no RM GPU at this PCI location", (uint64_t) bus << 8 | slot, n);
        nvga_rm_close(rm);
        return NV_ERR_INVALID_DEVICE;
    }
    if (o->open_gpu(rm->gpu_id, rm->sp, NV_TRUE) != 0) {   /* nvidia_dev_get: 0 on success */
        nvga_rm_close(rm);
        return NV_ERR_OPERATING_SYSTEM;
    }
    rm->gpu_open = 1;

    NvHandle client = 0;
    nvidia_kernel_rmapi_ops_t a;
    nvga_zero(&a, sizeof a);
    a.op = NV04_ALLOC;
    a.params.alloc.hClass = NV01_ROOT;
    a.params.alloc.pAllocParms = NV_PTR_TO_NvP64(&client);
    nvga_call(rm, &a);
    if (a.params.alloc.status != NV_OK || !client) {
        uint32_t st = a.params.alloc.status ? a.params.alloc.status : NV_ERR_GENERIC;
        nvga_rm_close(rm);
        return st;
    }
    rm->h_client = client;

    NV0000_CTRL_GPU_GET_ID_INFO_V2_PARAMS id;
    nvga_zero(&id, sizeof id);
    id.gpuId = rm->gpu_id;
    uint32_t st = nvga_rm_control(rm, rm->h_client, NV0000_CTRL_CMD_GPU_GET_ID_INFO_V2, &id, sizeof id);
    if (st == NV_OK) {
        rm->device_instance = id.deviceInstance;
        NV0080_ALLOC_PARAMETERS dev;
        nvga_zero(&dev, sizeof dev);
        dev.deviceId = id.deviceInstance;
        dev.hClientShare = rm->h_client;
        rm->h_device = 0x4e4a0000u | (id.deviceInstance & 0xffu);
        st = nvga_rm_alloc(rm, rm->h_client, rm->h_device, NV01_DEVICE_0, &dev);
        if (st != NV_OK)
            rm->h_device = 0;
    }
    if (st == NV_OK) {
        NV2080_ALLOC_PARAMETERS sub;
        nvga_zero(&sub, sizeof sub);
        rm->h_subdevice = rm->h_device | 0x8000u;
        st = nvga_rm_alloc(rm, rm->h_device, rm->h_subdevice, NV20_SUBDEVICE_0, &sub);
        if (st != NV_OK)
            rm->h_subdevice = 0;
    }
    rm->last_status = st;
    if (st == NV_OK) {
        /* semaphore-surface layout, as NVKMS KAPI asks it (nvkms-kapi.c); failing is not fatal: no holds then */
        NV2080_CTRL_FB_GET_SEMAPHORE_SURFACE_LAYOUT_PARAMS lay;
        nvga_zero(&lay, sizeof lay);
        if (nvga_rm_control(rm, rm->h_subdevice, NV2080_CTRL_CMD_FB_GET_SEMAPHORE_SURFACE_LAYOUT, &lay, sizeof lay) == NV_OK
            && lay.size)
            rm->sem_stride = (uint32_t) lay.size, rm->sem_max_off = (uint32_t) lay.maxSubmittedSemaphoreValueOffset,
            rm->sem_caps = lay.caps;
        else
            nvga_lg(rm, "no semaphore-surface layout", rm->gpu_id, 0);
    }
    if (st != NV_OK) {
        nvga_lg(rm, "device/subdevice failed", rm->gpu_id, st);
        nvga_rm_close(rm);
        return st;
    }
    nvga_lg(rm, "RM open", rm->gpu_id, rm->h_client);
    return NV_OK;
}

void nvga_rm_close(struct nvga_rm *rm)
{
    nvidia_modeset_rm_ops_t *o = nvga_ops_of(rm);
    for (uint32_t i = 0; i < rm->sem_hw; i++)
        if (rm->sem[i].h_surface)
            sem_release(rm, &rm->sem[i]);
    for (uint32_t i = 0; i < rm->mem_hw; i++)
        if (rm->mem[i].handle)
            be_vram_free(rm, rm->mem[i].handle);
    if (rm->h_client)
        nvga_ce_close(rm);
    if (rm->h_client) {
        /* freeing the client frees device, subdevice and anything left */
        nvidia_kernel_rmapi_ops_t f;
        nvga_zero(&f, sizeof f);
        f.op = NV01_FREE;
        f.params.free.hRoot = rm->h_client;
        f.params.free.hObjectParent = rm->h_client;
        f.params.free.hObjectOld = rm->h_client;
        nvga_call(rm, &f);
        if (f.params.free.status != NV_OK)
            nvga_lg(rm, "client free failed", rm->h_client, f.params.free.status);
        rm->h_client = rm->h_device = rm->h_subdevice = 0;
    }
    if (rm->gpu_open)
        o->close_gpu(rm->gpu_id, rm->sp, NV_TRUE), rm->gpu_open = 0;
    if (o->free_stack && rm->sp)
        o->free_stack(rm->sp);
    rm->sp = 0;
}

void nvga_rm_backend(struct nvga_rm *rm, struct nvga_backend *be)
{
    nvga_zero(be, sizeof *be);
    be->ctx = rm;
    be->client = rm->h_client;
    be->vram_alloc = be_vram_alloc;
    be->vram_free = be_vram_free;
    be->share = be_share;
    be->client_of_task = be_client_of_task;
    be->fd_of_task = be_fd_of_task;
    be->export_fd = be_export_fd;
    be->copy = be_copy;
    be->copy_rows = be_copy_rows;
    be->sem_ref = be_sem_ref;
    be->sem_read = be_sem_read;
    be->sem_unref = be_sem_unref;
    be->sem_ref_fd = be_sem_ref_fd;
    be->flip = be_flip;
    be->now_ns = be_now;
    be->log = be_log;
    be->sem_arm = be_sem_arm;
    be->sem_disarm = be_sem_disarm;
}

/* ---- P7 (2508c38b:docs/historico/diseno/NVGA-P7-legado.md): WindowServer's legacy blits ---- */

/* A kernel BAR1 window over bytes [off, off + len) of memory h, page aligned as the RM maps it. *va: byte off. */
static uint32_t bar1_window(struct nvga_rm *rm, uint32_t h, uint64_t bytes, uint64_t off, uint64_t len,
                            volatile uint8_t **va, NvP64 *linear)
{
    const uint64_t at = off & ~0xfffull, end = (off + len + 0xfffull) & ~0xfffull;
    nvidia_kernel_rmapi_ops_t o;
    nvga_zero(&o, sizeof o);
    o.op = NV04_MAP_MEMORY;
    o.params.mapMemory.hClient = rm->h_client;
    o.params.mapMemory.hDevice = rm->h_subdevice;
    o.params.mapMemory.hMemory = h;
    o.params.mapMemory.offset = at;
    o.params.mapMemory.length = (end < bytes ? end : bytes) - at;
    o.params.mapMemory.flags = DRF_DEF(OS33, _FLAGS, _ACCESS, _READ_WRITE);
    nvga_call(rm, &o);
    if (o.params.mapMemory.status != NV_OK) {
        rm->last_status = o.params.mapMemory.status;
        nvga_lg(rm, "blit: BAR1 map failed", off, o.params.mapMemory.status);
        return o.params.mapMemory.status;
    }
    *linear = o.params.mapMemory.pLinearAddress;
    *va = (volatile uint8_t *) NvP64_VALUE(o.params.mapMemory.pLinearAddress) + (off - at);
    return NV_OK;
}

static void bar1_unwindow(struct nvga_rm *rm, uint32_t h, NvP64 linear)
{
    nvidia_kernel_rmapi_ops_t u;
    nvga_zero(&u, sizeof u);
    u.op = NV04_UNMAP_MEMORY;
    u.params.unmapMemory.hClient = rm->h_client;
    u.params.unmapMemory.hDevice = rm->h_subdevice;
    u.params.unmapMemory.hMemory = h;
    u.params.unmapMemory.pLinearAddress = linear;
    nvga_call(rm, &u);
    if (u.params.unmapMemory.status != NV_OK)
        nvga_lg(rm, "blit: BAR1 unmap failed", h, u.params.unmapMemory.status);
}

/* memmove over BAR1 (uncached): volatile byte and 32-bit accesses, never turned into a call */
static void bar1_move(volatile uint8_t *d, const volatile uint8_t *s, uint32_t n)
{
    if (d == s || !n)
        return;
    const int words = !(((uintptr_t) d | (uintptr_t) s | n) & 3u);
    if (d < s || d >= s + n) {
        if (words)
            for (uint32_t i = 0; i < n; i += 4)
                *(volatile uint32_t *) (d + i) = *(const volatile uint32_t *) (s + i);
        else
            for (uint32_t i = 0; i < n; i++)
                d[i] = s[i];
    } else if (words) {
        for (uint32_t i = n; i; i -= 4)
            *(volatile uint32_t *) (d + i - 4) = *(const volatile uint32_t *) (s + i - 4);
    } else {
        for (uint32_t i = n; i; i--)
            d[i - 1] = s[i - 1];
    }
}

static void bar1_fill(volatile uint8_t *d, uint32_t n, uint32_t v, uint32_t bpp)
{
    for (uint32_t i = 0; i < n; i += bpp) {
        if (bpp == 4)
            *(volatile uint32_t *) (d + i) = v;
        else if (bpp == 2)
            *(volatile uint16_t *) (d + i) = (uint16_t) v;
        else
            d[i] = (uint8_t) v;
    }
}

/* Through BAR1, in chunks of lines whose windows stay within NVGA_RM_CHUNK. In place (s == d) one window covers both
 * the source and the destination lines of a chunk, and the chunks go in memmove's order. */
static uint32_t bar1_blit(struct nvga_rm *rm, struct nvga_rm_mem *d, struct nvga_rm_mem *s, const struct nvga_rm_blit *b)
{
    const uint64_t shift = s == d ? (b->dst_off > b->src_off ? b->dst_off - b->src_off : b->src_off - b->dst_off) : 0;
    const uint64_t pitch = b->dst_pitch ? b->dst_pitch : b->width_bytes;
    const uint64_t span1 = pitch + shift;                    /* one line, with its source when in place */
    if (span1 > NVGA_RM_CHUNK)
        return NV_ERR_NOT_SUPPORTED;
    uint32_t per = (uint32_t) ((NVGA_RM_CHUNK - span1) / pitch) + 1u;
    const int up = s == d && b->dst_off > b->src_off;
    for (uint32_t done = 0; done < b->lines;) {
        const uint32_t k = per < b->lines - done ? per : b->lines - done;
        const uint32_t first = up ? b->lines - done - k : done;   /* the chunk's lines [first, first + k) */
        const uint64_t dlo = b->dst_off + (uint64_t) first * b->dst_pitch;
        const uint64_t dlen = (uint64_t) (k - 1u) * b->dst_pitch + b->width_bytes;
        volatile uint8_t *dv = 0, *sv = 0;
        NvP64 dl = 0, sl = 0;
        uint32_t st;
        if (s == d) {
            const uint64_t slo = b->src_off + (uint64_t) first * b->src_pitch;
            const uint64_t lo = dlo < slo ? dlo : slo, hi = (dlo > slo ? dlo : slo) + dlen;
            if ((st = bar1_window(rm, d->handle, d->bytes, lo, hi - lo, &dv, &dl)) != NV_OK)
                return st;
            sv = dv + (slo - lo);
            dv += dlo - lo;
        } else {
            if ((st = bar1_window(rm, d->handle, d->bytes, dlo, dlen, &dv, &dl)) != NV_OK)
                return st;
            if (s) {
                const uint64_t slo = b->src_off + (uint64_t) first * b->src_pitch;
                const uint64_t slen = (uint64_t) (k - 1u) * b->src_pitch + b->width_bytes;
                if ((st = bar1_window(rm, s->handle, s->bytes, slo, slen, &sv, &sl)) != NV_OK) {
                    bar1_unwindow(rm, d->handle, dl);
                    return st;
                }
            }
        }
        const int in = nvga_pm_enter(rm);
        for (uint32_t i = 0; i < k; i++) {
            const uint32_t j = up ? k - 1u - i : i;
            if (s)
                bar1_move(dv + (uint64_t) j * b->dst_pitch, sv + (uint64_t) j * b->src_pitch, b->width_bytes);
            else
                bar1_fill(dv + (uint64_t) j * b->dst_pitch, b->width_bytes, b->fill, b->bpp);
        }
        if (in)
            rm->ptrs.pm_leave();
        if (sl)
            bar1_unwindow(rm, s->handle, sl);
        bar1_unwindow(rm, d->handle, dl);
        done += k;
    }
    return NV_OK;
}

static int range_in(const struct nvga_rm_mem *m, uint64_t off, uint32_t pitch, uint32_t lines, uint32_t width)
{
    if (lines > 1 && pitch < width)
        return 0;
    const uint64_t span = (uint64_t) (lines - 1u) * pitch + width;   /* < 2^64: lines and pitch are 32-bit */
    return off <= m->bytes && span <= m->bytes - off;
}

uint32_t nvga_rm_blit(struct nvga_rm *rm, const struct nvga_rm_blit *b)
{
    struct nvga_rm_mem *d = b ? mem_of(rm, b->dst) : 0, *s = b && b->src ? mem_of(rm, b->src) : 0;
    if (!d || (b->src && !s) || !b->lines || !b->width_bytes)
        return NV_ERR_INVALID_ARGUMENT;
    if (!range_in(d, b->dst_off, b->dst_pitch, b->lines, b->width_bytes))
        return NV_ERR_INVALID_ARGUMENT;
    if (s && !range_in(s, b->src_off, b->src_pitch, b->lines, b->width_bytes))
        return NV_ERR_INVALID_ARGUMENT;
    if (!s && ((b->bpp != 1 && b->bpp != 2 && b->bpp != 4) || b->width_bytes % b->bpp))
        return NV_ERR_INVALID_ARGUMENT;
    struct nvga_rm_blit c = *b;
    if (!s)
        c.fill &= b->bpp == 4 ? 0xffffffffu : b->bpp == 2 ? 0xffffu : 0xffu;
    if (s == d) {   /* in place: overlapping only with one pitch; else as two memories */
        const uint64_t dend = c.dst_off + (uint64_t) (c.lines - 1u) * c.dst_pitch + c.width_bytes;
        const uint64_t send = c.src_off + (uint64_t) (c.lines - 1u) * c.src_pitch + c.width_bytes;
        const int overlap = c.dst_off < send && c.src_off < dend;
        if (overlap && c.dst_pitch != c.src_pitch)
            return NV_ERR_INVALID_ARGUMENT;
        if (c.dst_off == c.src_off)
            return NV_OK;            /* onto itself */
    }
    if (rm->ce.mode != NVGA_COPY_BAR1) {
        uint32_t st = nvga_ce_blit(rm, d, s, &c);
        if (st != NVGA_CE_USE_BAR1)
            return st;
    }
    const uint64_t t0 = rm->sys.now_ns ? rm->sys.now_ns(rm->sys.ctx) : 0;
    uint32_t st = bar1_blit(rm, d, s, &c);
    if (st == NV_OK) {
        rm->ce.st.blit_bar1++;
        rm->ce.st.blit_lines += c.lines;
        rm->ce.st.bar1_ns += (rm->sys.now_ns ? rm->sys.now_ns(rm->sys.ctx) : 0) - t0;
    }
    return st;
}
