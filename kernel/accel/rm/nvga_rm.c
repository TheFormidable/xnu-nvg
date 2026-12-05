/* SPDX-License-Identifier: Apache-2.0
 * NVGA fase A3: the nvga core's backend on NVGRM. See nvga_rm.h. Every RM call goes through the RM ops NVGRM hands
 * out (rm_kernel_rmapi_op), in the caller's thread, the way NVKMS calls the RM (nvkms-rmapi-dgpu.c); the allocation
 * attributes follow NVKMS KAPI's offscreen video memory (nvkms-kapi.c, nvKmsKapiAllocateVideoMemory).
 */
#include "nvga_rm.h"

#include "nvtypes.h"
#include "nvstatus.h"
#include "nvos.h"
#include "nvmisc.h"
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
#include "nv-kernel-rmapi-ops.h"
#include "nv-modeset-interface.h"

_Static_assert(sizeof(nvidia_modeset_rm_ops_t) <= sizeof(((struct nvga_rm *)0)->rm_ops), "rm_ops storage");

#define NVGA_RM_HEAP_OWNER 0x4e564741u   /* 'NVGA': the heap owner id of NVGA's allocations */
#define NVGA_RM_VERSION    "620.70.06"

static nvidia_modeset_rm_ops_t *ops_of(struct nvga_rm *rm) { return (nvidia_modeset_rm_ops_t *) (void *) rm->rm_ops; }

static void zero(void *p, unsigned long n)
{
    volatile unsigned char *b = p;   /* volatile: never turned into a call the kext would have to define */
    while (n--) *b++ = 0;
}

static void lg(struct nvga_rm *rm, const char *what, uint64_t a, uint64_t b)
{
    if (rm->sys.log)
        rm->sys.log(rm->sys.ctx, what, a, b);
}

static void call(struct nvga_rm *rm, nvidia_kernel_rmapi_ops_t *o)
{
    ops_of(rm)->op(rm->sp, o);
}

static uint32_t rm_alloc(struct nvga_rm *rm, uint32_t parent, uint32_t obj, uint32_t cls, void *params)
{
    nvidia_kernel_rmapi_ops_t o;
    zero(&o, sizeof o);
    o.op = NV04_ALLOC;
    o.params.alloc.hRoot = rm->h_client;
    o.params.alloc.hObjectParent = parent;
    o.params.alloc.hObjectNew = obj;
    o.params.alloc.hClass = cls;
    o.params.alloc.pAllocParms = NV_PTR_TO_NvP64(params);
    call(rm, &o);
    return o.params.alloc.status;
}

static uint32_t rm_free(struct nvga_rm *rm, uint32_t parent, uint32_t obj)
{
    nvidia_kernel_rmapi_ops_t o;
    zero(&o, sizeof o);
    o.op = NV01_FREE;
    o.params.free.hRoot = rm->h_client;
    o.params.free.hObjectParent = parent;
    o.params.free.hObjectOld = obj;
    call(rm, &o);
    return o.params.free.status;
}

static uint32_t rm_control(struct nvga_rm *rm, uint32_t obj, uint32_t cmd, void *params, uint32_t size)
{
    nvidia_kernel_rmapi_ops_t o;
    zero(&o, sizeof o);
    o.op = NV04_CONTROL;
    o.params.control.hClient = rm->h_client;
    o.params.control.hObject = obj;
    o.params.control.cmd = cmd;
    o.params.control.params = NV_PTR_TO_NvP64(params);
    o.params.control.paramsSize = size;
    call(rm, &o);
    return o.params.control.status;
}

static struct nvga_rm_mem *mem_of(struct nvga_rm *rm, uint32_t h)
{
    for (uint32_t i = 0; i < NVGA_RM_MAX_MEM; i++)
        if (h && rm->mem[i].handle == h)
            return &rm->mem[i];
    return 0;
}

static uint32_t new_handle(struct nvga_rm *rm)
{
    /* 0x4e47xxxx: NVGA's objects under its own client; the RM refuses a handle already in use, so a wrap that
     * reached a live one fails cleanly, never aliases */
    uint32_t h = 0x4e470000u | (rm->next_handle++ & 0xffffu);
    if ((h & 0xffffu) == 0)
        h = 0x4e470000u | (rm->next_handle++ & 0xffffu);
    return h;
}

/* ---- the nvga_backend entries ---- */

static uint32_t be_vram_alloc(void *ctx, uint64_t bytes, uint32_t layout, uint32_t *rm_memory, uint64_t *granted)
{
    struct nvga_rm *rm = ctx;
    struct nvga_rm_mem *slot = mem_of(rm, 0);
    for (uint32_t i = 0; !slot && i < NVGA_RM_MAX_MEM; i++)
        if (!rm->mem[i].handle)
            slot = &rm->mem[i];
    if (!slot)
        return NV_ERR_INSUFFICIENT_RESOURCES;
    if (layout != NVGA_LAYOUT_PITCH)
        return NV_ERR_NOT_SUPPORTED;                 /* NVGA-D6: v1 shares pitch-linear only */
    NV_MEMORY_ALLOCATION_PARAMS p;
    zero(&p, sizeof p);
    p.owner = NVGA_RM_HEAP_OWNER;
    p.type = NVOS32_TYPE_IMAGE;
    p.flags = NVOS32_ALLOC_FLAGS_NO_SCANOUT | NVOS32_ALLOC_FLAGS_FORCE_MEM_GROWS_UP;
    p.size = (bytes + 0xffffull) & ~0xffffull;
    p.attr = DRF_DEF(OS32, _ATTR, _FORMAT, _PITCH) | DRF_DEF(OS32, _ATTR, _LOCATION, _VIDMEM) |
             DRF_DEF(OS32, _ATTR, _PHYSICALITY, _NONCONTIGUOUS);
    p.attr2 = DRF_DEF(OS32, _ATTR2, _GPU_CACHEABLE, _NO);
    uint32_t h = new_handle(rm);
    uint32_t st = rm_alloc(rm, rm->h_device, h, NV01_MEMORY_LOCAL_USER, &p);
    rm->last_status = st;
    if (st != NV_OK) {
        lg(rm, "vram_alloc failed", bytes, st);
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
    struct nvga_rm_mem *slot = 0;
    for (uint32_t i = 0; !slot && i < NVGA_RM_MAX_MEM; i++)
        if (!rm->mem[i].handle)
            slot = &rm->mem[i];
    if (!slot)
        return NV_ERR_INSUFFICIENT_RESOURCES;
    nvidia_kernel_rmapi_ops_t d;
    zero(&d, sizeof d);
    d.op = NV04_DUP_OBJECT;
    d.params.dupObject.hClient = rm->h_client;
    d.params.dupObject.hParent = rm->h_device;
    d.params.dupObject.hObject = new_handle(rm);
    d.params.dupObject.hClientSrc = h_client_src;
    d.params.dupObject.hObjectSrc = h_src;
    call(rm, &d);
    rm->last_status = d.params.dupObject.status;
    if (d.params.dupObject.status != NV_OK) {
        lg(rm, "adopt (dup) failed", ((uint64_t) h_client_src << 32) | h_src, d.params.dupObject.status);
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
        lg(rm, "vram_free of an unknown handle", rm_memory, 0);
        return;
    }
    uint32_t st = rm_free(rm, rm->h_device, rm_memory);
    if (st != NV_OK)
        lg(rm, "vram_free failed", rm_memory, st);   /* the slot is kept: the object may still exist */
    else
        m->handle = 0, m->bytes = 0;
}

static uint32_t be_share(void *ctx, uint32_t rm_memory, uint32_t client, int grant)
{
    struct nvga_rm *rm = ctx;
    if (!mem_of(rm, rm_memory))
        return NV_ERR_INVALID_OBJECT_HANDLE;
    nvidia_kernel_rmapi_ops_t o;
    zero(&o, sizeof o);
    o.op = NV04_SHARE;
    o.params.share.hClient = rm->h_client;
    o.params.share.hObject = rm_memory;
    o.params.share.sharePolicy.target = client;
    o.params.share.sharePolicy.type = RS_SHARE_TYPE_CLIENT;
    o.params.share.sharePolicy.action = grant ? 0 : RS_SHARE_ACTION_FLAG_REVOKE;
    RS_ACCESS_MASK_ADD(&o.params.share.sharePolicy.accessMask, RS_ACCESS_DUP_OBJECT);
    call(rm, &o);
    rm->last_status = o.params.share.status;
    if (o.params.share.status != NV_OK)
        lg(rm, grant ? "share failed" : "revoke failed", rm_memory, o.params.share.status);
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
    zero(&p, sizeof p);
    p.fd = fd;
    p.object.type = NV0000_CTRL_OS_UNIX_EXPORT_OBJECT_TYPE_RM;
    p.object.data.rmObject.hDevice = rm->h_device;
    p.object.data.rmObject.hParent = rm->h_device;
    p.object.data.rmObject.hObject = rm_memory;
    uint32_t st = rm_control(rm, rm->h_client, NV0000_CTRL_CMD_OS_UNIX_EXPORT_OBJECT_TO_FD, &p, sizeof p);
    rm->last_status = st;
    if (st != NV_OK)
        lg(rm, "export to fd failed", ((uint64_t) (uint32_t) fd << 32) | rm_memory, st);
    return st;
}

static uint32_t be_copy(void *ctx, uint32_t rm_memory, uint64_t sys_cookie, uint64_t bytes, int to_vram)
{
    struct nvga_rm *rm = ctx;
    struct nvga_rm_mem *m = mem_of(rm, rm_memory);
    if (!m || bytes > m->bytes || !rm->sys.copy)
        return NV_ERR_INVALID_ARGUMENT;
    for (uint64_t off = 0; off < bytes; off += NVGA_RM_CHUNK) {
        uint64_t n = bytes - off < NVGA_RM_CHUNK ? bytes - off : NVGA_RM_CHUNK;
        nvidia_kernel_rmapi_ops_t o;
        zero(&o, sizeof o);
        o.op = NV04_MAP_MEMORY;
        o.params.mapMemory.hClient = rm->h_client;
        o.params.mapMemory.hDevice = rm->h_subdevice;
        o.params.mapMemory.hMemory = rm_memory;
        o.params.mapMemory.offset = off;
        o.params.mapMemory.length = n;
        o.params.mapMemory.flags = DRF_DEF(OS33, _FLAGS, _ACCESS, _READ_WRITE);
        call(rm, &o);
        if (o.params.mapMemory.status != NV_OK) {
            rm->last_status = o.params.mapMemory.status;
            lg(rm, "BAR1 map failed", off, o.params.mapMemory.status);
            return o.params.mapMemory.status;
        }
        volatile void *va = NvP64_VALUE(o.params.mapMemory.pLinearAddress);
        uint32_t cst = rm->sys.copy(rm->sys.ctx, sys_cookie, off, va, n, to_vram);
        nvidia_kernel_rmapi_ops_t u;
        zero(&u, sizeof u);
        u.op = NV04_UNMAP_MEMORY;
        u.params.unmapMemory.hClient = rm->h_client;
        u.params.unmapMemory.hDevice = rm->h_subdevice;
        u.params.unmapMemory.hMemory = rm_memory;
        u.params.unmapMemory.pLinearAddress = o.params.mapMemory.pLinearAddress;
        call(rm, &u);
        if (u.params.unmapMemory.status != NV_OK)
            lg(rm, "BAR1 unmap failed", off, u.params.unmapMemory.status);
        if (cst)
            return NV_ERR_OPERATING_SYSTEM;
    }
    return NV_OK;
}

/* Kernel mapping of the page that holds byte `at` of memory h (allocated under the device), as KAPI maps semaphore
 * memory (nvRmApiMapMemory on the device, flags 0). */
static uint32_t map_page(struct nvga_rm *rm, uint32_t h, uint64_t at, uint64_t *map, uint32_t *off)
{
    nvidia_kernel_rmapi_ops_t o;
    zero(&o, sizeof o);
    o.op = NV04_MAP_MEMORY;
    o.params.mapMemory.hClient = rm->h_client;
    o.params.mapMemory.hDevice = rm->h_device;
    o.params.mapMemory.hMemory = h;
    o.params.mapMemory.offset = at & ~0xfffull;
    o.params.mapMemory.length = 0x1000;
    call(rm, &o);
    if (o.params.mapMemory.status != NV_OK)
        return o.params.mapMemory.status;
    *map = (uint64_t) (uintptr_t) NvP64_VALUE(o.params.mapMemory.pLinearAddress);
    *off = (uint32_t) (at & 0xfffull);
    return NV_OK;
}

static void unmap_page(struct nvga_rm *rm, uint32_t h, uint64_t map)
{
    nvidia_kernel_rmapi_ops_t u;
    zero(&u, sizeof u);
    u.op = NV04_UNMAP_MEMORY;
    u.params.unmapMemory.hClient = rm->h_client;
    u.params.unmapMemory.hDevice = rm->h_device;
    u.params.unmapMemory.hMemory = h;
    u.params.unmapMemory.pLinearAddress = NV_PTR_TO_NvP64((void *) (uintptr_t) map);
    call(rm, &u);
    if (u.params.unmapMemory.status != NV_OK)
        lg(rm, "semaphore unmap failed", h, u.params.unmapMemory.status);
}

static void sem_release(struct nvga_rm *rm, struct nvga_rm_sem *e)
{
    if (e->max_map)
        unmap_page(rm, e->h_max, e->max_map);
    if (e->map)
        unmap_page(rm, e->h_mem, e->map);
    /* REF_MEMORY duplicated the memories under the device (nvKmsKapiFreeSemaphoreSurface frees them there) */
    if (e->h_max && e->h_max != e->h_mem)
        rm_free(rm, rm->h_device, e->h_max);
    if (e->h_mem)
        rm_free(rm, rm->h_device, e->h_mem);
    if (e->h_surface)
        rm_free(rm, rm->h_subdevice, e->h_surface);
    zero(e, sizeof *e);
}

static struct nvga_rm_sem *sem_slot(struct nvga_rm *rm, uint32_t *slot)
{
    for (uint32_t i = 0; i < NVGA_RM_MAX_SEM; i++)
        if (!rm->sem[i].h_surface) {
            *slot = i;
            return &rm->sem[i];
        }
    return 0;
}

/* A live entry for the same semaphore: same index, and a memory the RM says is a duplicate of `h_mem` (both
 * REF_MEMORY duplicates of one semaphore surface share its memory descriptor, memIsDuplicate). Handles are not
 * compared: the writer may free its object and reuse the handle for another surface while a hold still has the old. */
static struct nvga_rm_sem *sem_same(struct nvga_rm *rm, const struct nvga_rm_sem *e, uint32_t index)
{
    for (uint32_t i = 0; i < NVGA_RM_MAX_SEM; i++) {
        struct nvga_rm_sem *o = &rm->sem[i];
        if (o == e || !o->refs || o->index != index || !o->h_mem)
            continue;
        NV0000_CTRL_CLIENT_OBJECTS_ARE_DUPLICATES_PARAMS q;
        zero(&q, sizeof q);
        q.hObject1 = o->h_mem;
        q.hObject2 = e->h_mem;
        if (rm_control(rm, rm->h_client, NV0000_CTRL_CMD_CLIENT_OBJECTS_ARE_DUPLICATES, &q, sizeof q) == NV_OK &&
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
    zero(&ref, sizeof ref);
    uint32_t st = rm_control(rm, e->h_surface, NV_SEMAPHORE_SURFACE_CTRL_CMD_REF_MEMORY, &ref, sizeof ref);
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
        lg(rm, "semaphore surface ref/map failed", e->h_surface, st);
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
    zero(&d, sizeof d);
    d.op = NV04_DUP_OBJECT;
    d.params.dupObject.hClient = rm->h_client;
    d.params.dupObject.hParent = rm->h_subdevice;
    d.params.dupObject.hObject = new_handle(rm);
    d.params.dupObject.hClientSrc = client;
    d.params.dupObject.hObjectSrc = object;
    call(rm, &d);
    uint32_t st = d.params.dupObject.status;
    if (st != NV_OK) {
        rm->last_status = st;
        lg(rm, "semaphore surface dup failed", ((uint64_t) client << 32) | object, st);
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
    zero(&imp, sizeof imp);
    imp.fd = fd;
    imp.object.type = NV0000_CTRL_OS_UNIX_EXPORT_OBJECT_TYPE_RM;
    imp.object.data.rmObject.hDevice = rm->h_device;
    imp.object.data.rmObject.hParent = rm->h_subdevice;
    imp.object.data.rmObject.hObject = new_handle(rm);
    uint32_t st = rm_control(rm, rm->h_client, NV0000_CTRL_CMD_OS_UNIX_IMPORT_OBJECT_FROM_FD, &imp, sizeof imp);
    if (st != NV_OK) {
        rm->last_status = st;
        lg(rm, "timeline import from fd failed", (uint32_t) fd, st);
        return st;
    }
    const uint32_t h = imp.object.data.rmObject.hObject;
    NV0000_CTRL_CLIENT_GET_HANDLE_INFO_PARAMS info;
    zero(&info, sizeof info);
    info.hObject = h;
    info.index = NV0000_CTRL_CMD_CLIENT_GET_HANDLE_INFO_INDEX_CLASSID;
    st = rm_control(rm, rm->h_client, NV0000_CTRL_CMD_CLIENT_GET_HANDLE_INFO, &info, sizeof info);
    if (st != NV_OK || info.data.iResult != NV_SEMAPHORE_SURFACE) {
        /* what the ICD exports for a timeline is still to be measured: the class it was goes to the log */
        lg(rm, "imported timeline is not a semaphore surface (class)", h, st != NV_OK ? st : info.data.iResult);
        if (st != NV_OK)
            rm->last_status = st;
        rm_free(rm, rm->h_subdevice, h);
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
    struct nvga_rm_sem *e = &rm->sem[sem_ref - 1];
    if (e->max_map) {
        /* 32-bit GPU semaphores: max submitted first, then the value (nvidia-drm __nv_drm_get_semsurf_ctx_seqno) */
        uint64_t max = *(volatile uint64_t *) (uintptr_t) (e->max_map + e->max_off);
        __asm__ __volatile__("" ::: "memory");
        uint64_t v = *(volatile uint32_t *) (uintptr_t) (e->map + e->off);
        if ((max & 0xffffffffull) < v)
            max -= 0x100000000ull;
        *value = v | (max & 0xffffffff00000000ull);
    } else {
        *value = *(volatile uint64_t *) (uintptr_t) (e->map + e->off);
    }
    return NV_OK;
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
    (void) b;
    lg(rm, what, ((uint64_t) surface << 32) | plane, a);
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
    zero(rm, sizeof *rm);
    rm->ptrs = *ptrs;
    rm->sys = *sys;
    rm->next_handle = 1;
    if (ptrs->abi != NVG_RM_PTRS_ABI || !ptrs->get_rm_ops || !ptrs->version || !str_eq(ptrs->version, NVGA_RM_VERSION))
        return NV_ERR_NOT_SUPPORTED;
    nvidia_modeset_rm_ops_t *o = ops_of(rm);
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
        lg(rm, "no RM GPU at this PCI location", (uint64_t) bus << 8 | slot, n);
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
    zero(&a, sizeof a);
    a.op = NV04_ALLOC;
    a.params.alloc.hClass = NV01_ROOT;
    a.params.alloc.pAllocParms = NV_PTR_TO_NvP64(&client);
    call(rm, &a);
    if (a.params.alloc.status != NV_OK || !client) {
        uint32_t st = a.params.alloc.status ? a.params.alloc.status : NV_ERR_GENERIC;
        nvga_rm_close(rm);
        return st;
    }
    rm->h_client = client;

    NV0000_CTRL_GPU_GET_ID_INFO_V2_PARAMS id;
    zero(&id, sizeof id);
    id.gpuId = rm->gpu_id;
    uint32_t st = rm_control(rm, rm->h_client, NV0000_CTRL_CMD_GPU_GET_ID_INFO_V2, &id, sizeof id);
    if (st == NV_OK) {
        rm->device_instance = id.deviceInstance;
        NV0080_ALLOC_PARAMETERS dev;
        zero(&dev, sizeof dev);
        dev.deviceId = id.deviceInstance;
        dev.hClientShare = rm->h_client;
        rm->h_device = 0x4e4a0000u | (id.deviceInstance & 0xffu);
        st = rm_alloc(rm, rm->h_client, rm->h_device, NV01_DEVICE_0, &dev);
        if (st != NV_OK)
            rm->h_device = 0;
    }
    if (st == NV_OK) {
        NV2080_ALLOC_PARAMETERS sub;
        zero(&sub, sizeof sub);
        rm->h_subdevice = rm->h_device | 0x8000u;
        st = rm_alloc(rm, rm->h_device, rm->h_subdevice, NV20_SUBDEVICE_0, &sub);
        if (st != NV_OK)
            rm->h_subdevice = 0;
    }
    rm->last_status = st;
    if (st == NV_OK) {
        /* semaphore-surface layout, as NVKMS KAPI asks it (nvkms-kapi.c); failing is not fatal: no holds then */
        NV2080_CTRL_FB_GET_SEMAPHORE_SURFACE_LAYOUT_PARAMS lay;
        zero(&lay, sizeof lay);
        if (rm_control(rm, rm->h_subdevice, NV2080_CTRL_CMD_FB_GET_SEMAPHORE_SURFACE_LAYOUT, &lay, sizeof lay) == NV_OK
            && lay.size)
            rm->sem_stride = (uint32_t) lay.size, rm->sem_max_off = (uint32_t) lay.maxSubmittedSemaphoreValueOffset;
        else
            lg(rm, "no semaphore-surface layout", rm->gpu_id, 0);
    }
    if (st != NV_OK) {
        lg(rm, "device/subdevice failed", rm->gpu_id, st);
        nvga_rm_close(rm);
        return st;
    }
    lg(rm, "RM open", rm->gpu_id, rm->h_client);
    return NV_OK;
}

void nvga_rm_close(struct nvga_rm *rm)
{
    nvidia_modeset_rm_ops_t *o = ops_of(rm);
    for (uint32_t i = 0; i < NVGA_RM_MAX_SEM; i++)
        if (rm->sem[i].h_surface)
            sem_release(rm, &rm->sem[i]);
    for (uint32_t i = 0; i < NVGA_RM_MAX_MEM; i++)
        if (rm->mem[i].handle)
            be_vram_free(rm, rm->mem[i].handle);
    if (rm->h_client) {
        /* freeing the client frees device, subdevice and anything left */
        nvidia_kernel_rmapi_ops_t f;
        zero(&f, sizeof f);
        f.op = NV01_FREE;
        f.params.free.hRoot = rm->h_client;
        f.params.free.hObjectParent = rm->h_client;
        f.params.free.hObjectOld = rm->h_client;
        call(rm, &f);
        if (f.params.free.status != NV_OK)
            lg(rm, "client free failed", rm->h_client, f.params.free.status);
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
    zero(be, sizeof *be);
    be->ctx = rm;
    be->client = rm->h_client;
    be->vram_alloc = be_vram_alloc;
    be->vram_free = be_vram_free;
    be->share = be_share;
    be->client_of_task = be_client_of_task;
    be->fd_of_task = be_fd_of_task;
    be->export_fd = be_export_fd;
    be->copy = be_copy;
    be->sem_ref = be_sem_ref;
    be->sem_read = be_sem_read;
    be->sem_unref = be_sem_unref;
    be->sem_ref_fd = be_sem_ref_fd;
    be->flip = be_flip;
    be->now_ns = be_now;
    be->log = be_log;
}
