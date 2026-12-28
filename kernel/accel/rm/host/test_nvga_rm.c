/* SPDX-License-Identifier: GPL-3.0-only
 * Host test of nvga_rm.c (NVGA A3) against a recording double of the RM ops (test only: the kext always talks to
 * NVGRM's real rm_kernel_rmapi_op). Checks the exact RMAPI parameters NVGA sends, the chunked BAR1 page-on/off,
 * ownership through the nvgRmPointers table, the unwinding of every failure, and one grant end to end through the
 * nvga core.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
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

static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { fails++; fprintf(stderr, "%s:%d: CHECK(%s)\n", __FILE__, __LINE__, #c); } } while (0)

/* ---- the double ---- */
#define KCLIENT 0xc1d00042u
#define GPU_ID  0x2d83u
static struct {
    int stacks, opened, closed, client_freed;
    unsigned objects;                      /* live objects under KCLIENT (device, subdevice, memories) */
    unsigned maps, unmaps, fail_map_at, fail_alloc_class;
    uint64_t map_off[16], map_len[16];
    NVOS57_PARAMETERS last_share;
    NV_MEMORY_ALLOCATION_PARAMS last_mem;
    uint32_t last_mem_parent;
    unsigned char vram[64 << 20];          /* what BAR1 maps */
    /* semaphore surfaces */
    uint32_t sem_layout_size, sem_layout_max, sem_has_max, taken, fail_dup;
    uint32_t dups, dup_parent, dup_src_client, dup_src_obj, dup_new, dup_client;
    uint32_t sem_maps, sem_unmaps, freed[16], nfreed, free_parent;
    /* export to fd: the last request, and the client and object it was sent on */
    NV0000_CTRL_OS_UNIX_EXPORT_OBJECT_TO_FD_PARAMS last_export;
    uint32_t exports, export_client, export_object, fail_export;
    /* import from fd: which fd holds an exported object, and its class (0: nothing exported to it) */
    int32_t import_fd; uint32_t import_class, imports, import_parent, imported;
    /* REF_MEMORY hands out new memory handles each time (SEM_MEM/MAX_MEM | seq << 8); src[seq] is the semaphore
     * surface they come from, what OBJECTS_ARE_DUPLICATES compares (the memdesc, in the RM) */
    uint32_t import_src, refmems, src[64], dupq, fail_dupq, gen;   /* gen: the writer reused a freed handle */
    _Alignas(8) unsigned char semmem[2][8192];   /* [0] semaphore memory, [1] max-submitted memory */
} R;
#define SEM_MEM 0x5e000001u
#define MAX_MEM 0x5e000002u
#define IS_MEM(h, m) (((h) & 0xffff00ffu) == (m))
#define MEM_SEQ(h) (((h) >> 8) & 0xffu)

/* NV01_ROOT is class 0: "no failure" has to be a class that does not exist */
static void reset(void) { memset(&R, 0, sizeof R); R.fail_map_at = ~0u; R.fail_alloc_class = ~0u; }

static int d_alloc_stack(nvidia_modeset_stack_ptr *sp) { R.stacks++; *sp = (nvidia_modeset_stack_ptr) 0x5; return 0; }
static void d_free_stack(nvidia_modeset_stack_ptr sp) { (void) sp; R.stacks--; }
static NvU32 d_enum(nv_gpu_info_t *g)
{
    memset(g, 0, 2 * sizeof *g);
    g[0].gpu_id = 0x100; g[0].pci_info.bus = 3;                       /* another GPU */
    g[1].gpu_id = GPU_ID; g[1].pci_info.bus = 0x2d; g[1].pci_info.slot = 0;
    return 2;
}
static int d_open(NvU32 id, nvidia_modeset_stack_ptr sp, NvBool r) { (void) sp; (void) r; if (id != GPU_ID) return -1; R.opened++; return 0; }
static void d_close(NvU32 id, nvidia_modeset_stack_ptr sp, NvBool r) { (void) id; (void) sp; (void) r; R.closed++; }
static void d_op(nvidia_modeset_stack_ptr sp, void *cmd)
{
    (void) sp;
    nvidia_kernel_rmapi_ops_t *o = cmd;
    switch (o->op) {
    case NV04_ALLOC: {
        NVOS64_PARAMETERS *a = &o->params.alloc;
        if (a->hClass == R.fail_alloc_class) { a->status = NV_ERR_NO_MEMORY; return; }
        if (a->hClass == NV01_ROOT) { *(NvHandle *) NvP64_VALUE(a->pAllocParms) = KCLIENT; a->status = NV_OK; return; }
        if (a->hRoot != KCLIENT) { a->status = NV_ERR_INVALID_CLIENT; return; }
        if (a->hClass == NV01_MEMORY_LOCAL_USER) {
            R.last_mem = *(NV_MEMORY_ALLOCATION_PARAMS *) NvP64_VALUE(a->pAllocParms);
            R.last_mem_parent = a->hObjectParent;
        }
        if (a->hClass == NV01_MEMORY_LOCAL_USER && R.taken) { R.taken--; a->status = NV_ERR_INSERT_DUPLICATE_NAME; return; }
        R.objects++; a->status = NV_OK; return;
    }
    case NV01_FREE:
        R.free_parent = o->params.free.hObjectParent;
        if (R.nfreed < 16) R.freed[R.nfreed++] = o->params.free.hObjectOld;
        if (o->params.free.hObjectOld == KCLIENT) { R.client_freed++; R.objects = 0; }
        else R.objects--;
        o->params.free.status = NV_OK; return;
    case NV04_CONTROL:
        if (o->params.control.cmd == NV0000_CTRL_CMD_GPU_GET_ID_INFO_V2) {
            NV0000_CTRL_GPU_GET_ID_INFO_V2_PARAMS *p = NvP64_VALUE(o->params.control.params);
            p->deviceInstance = (p->gpuId == GPU_ID) ? 0 : 7;
        } else if (o->params.control.cmd == NV2080_CTRL_CMD_FB_GET_SEMAPHORE_SURFACE_LAYOUT) {
            NV2080_CTRL_FB_GET_SEMAPHORE_SURFACE_LAYOUT_PARAMS *p = NvP64_VALUE(o->params.control.params);
            if (!R.sem_layout_size) { o->params.control.status = NV_ERR_NOT_SUPPORTED; return; }
            p->size = R.sem_layout_size; p->maxSubmittedSemaphoreValueOffset = R.sem_layout_max;
        } else if (o->params.control.cmd == NV0000_CTRL_CMD_OS_UNIX_EXPORT_OBJECT_TO_FD) {
            R.exports++; R.export_client = o->params.control.hClient; R.export_object = o->params.control.hObject;
            R.last_export = *(NV0000_CTRL_OS_UNIX_EXPORT_OBJECT_TO_FD_PARAMS *) NvP64_VALUE(o->params.control.params);
            if (o->params.control.paramsSize != sizeof R.last_export) { o->params.control.status = NV_ERR_INVALID_PARAM_STRUCT; return; }
            if (R.fail_export) { o->params.control.status = R.fail_export; return; }
        } else if (o->params.control.cmd == NV0000_CTRL_CMD_OS_UNIX_IMPORT_OBJECT_FROM_FD) {
            NV0000_CTRL_OS_UNIX_IMPORT_OBJECT_FROM_FD_PARAMS *p = NvP64_VALUE(o->params.control.params);
            R.imports++;
            if (o->params.control.hClient != KCLIENT || o->params.control.hObject != KCLIENT ||
                o->params.control.paramsSize != sizeof *p || p->object.type != NV0000_CTRL_OS_UNIX_EXPORT_OBJECT_TYPE_RM) {
                o->params.control.status = NV_ERR_INVALID_ARGUMENT; return;
            }
            if (p->fd != R.import_fd || !R.import_class) { o->params.control.status = NV_ERR_INVALID_ARGUMENT; return; }
            R.import_parent = p->object.data.rmObject.hParent;
            R.imported = p->object.data.rmObject.hObject;
            R.dup_new = R.imported;               /* REF_MEMORY answers on it, as on a duplicated surface */
            R.dup_src_obj = R.import_src;         /* the timeline behind the fd */
            R.objects++;
        } else if (o->params.control.cmd == NV0000_CTRL_CMD_CLIENT_GET_HANDLE_INFO) {
            NV0000_CTRL_CLIENT_GET_HANDLE_INFO_PARAMS *p = NvP64_VALUE(o->params.control.params);
            if (p->index != NV0000_CTRL_CMD_CLIENT_GET_HANDLE_INFO_INDEX_CLASSID || !R.imported || p->hObject != R.imported) {
                o->params.control.status = NV_ERR_INVALID_OBJECT_HANDLE; return;
            }
            p->data.iResult = R.import_class;
        } else if (o->params.control.cmd == NV0000_CTRL_CMD_CLIENT_OBJECTS_ARE_DUPLICATES) {
            NV0000_CTRL_CLIENT_OBJECTS_ARE_DUPLICATES_PARAMS *p = NvP64_VALUE(o->params.control.params);
            R.dupq++;
            if (R.fail_dupq || o->params.control.hClient != KCLIENT || !IS_MEM(p->hObject1, SEM_MEM) || !IS_MEM(p->hObject2, SEM_MEM)) {
                o->params.control.status = NV_ERR_INVALID_OBJECT_HANDLE; return;
            }
            p->bDuplicates = R.src[MEM_SEQ(p->hObject1)] == R.src[MEM_SEQ(p->hObject2)];
        } else if (o->params.control.cmd == NV_SEMAPHORE_SURFACE_CTRL_CMD_REF_MEMORY) {
            NV_SEMAPHORE_SURFACE_CTRL_REF_MEMORY_PARAMS *p = NvP64_VALUE(o->params.control.params);
            if (o->params.control.hObject != R.dup_new) { o->params.control.status = NV_ERR_INVALID_OBJECT; return; }
            uint32_t q = R.refmems++ & 63;
            R.src[q] = R.dup_src_obj + (R.gen << 16);
            p->hSemaphoreMem = SEM_MEM | q << 8; p->hMaxSubmittedMem = R.sem_has_max ? (MAX_MEM | q << 8) : 0;
            R.objects += R.sem_has_max ? 2 : 1;
        }
        o->params.control.status = NV_OK; return;
    case NV04_DUP_OBJECT: {
        NVOS55_PARAMETERS *d = &o->params.dupObject;
        R.dups++;
        if (R.taken) { R.taken--; d->status = NV_ERR_INSERT_DUPLICATE_NAME; return; }
        if (R.fail_dup) { d->status = NV_ERR_INSUFFICIENT_PERMISSIONS; return; }
        R.dup_client = d->hClient; R.dup_parent = d->hParent; R.dup_src_client = d->hClientSrc; R.dup_src_obj = d->hObjectSrc; R.dup_new = d->hObject;
        R.objects++; d->status = NV_OK; return;
    }
    case NV04_SHARE: R.last_share = o->params.share; o->params.share.status = NV_OK; return;
    case NV04_MAP_MEMORY:
        if (IS_MEM(o->params.mapMemory.hMemory, SEM_MEM) || IS_MEM(o->params.mapMemory.hMemory, MAX_MEM)) {
            NvU64 off = o->params.mapMemory.offset;
            if ((off & 0xfff) || o->params.mapMemory.length != 0x1000 || off + 0x1000 > 8192) { o->params.mapMemory.status = NV_ERR_INVALID_LIMIT; return; }
            R.sem_maps++;
            o->params.mapMemory.pLinearAddress = NV_PTR_TO_NvP64(R.semmem[IS_MEM(o->params.mapMemory.hMemory, MAX_MEM)] + off);
            o->params.mapMemory.status = NV_OK; return;
        }
        if (R.maps == R.fail_map_at) { R.maps++; o->params.mapMemory.status = NV_ERR_NO_MEMORY; return; }
        R.map_off[R.maps] = o->params.mapMemory.offset; R.map_len[R.maps] = o->params.mapMemory.length; R.maps++;
        if (o->params.mapMemory.length > (16u << 20)) { o->params.mapMemory.status = NV_ERR_INVALID_LIMIT; return; }
        o->params.mapMemory.pLinearAddress = NV_PTR_TO_NvP64(R.vram + (o->params.mapMemory.offset % (32u << 20)));
        o->params.mapMemory.status = NV_OK; return;
    case NV04_UNMAP_MEMORY:
        if (IS_MEM(o->params.unmapMemory.hMemory, SEM_MEM) || IS_MEM(o->params.unmapMemory.hMemory, MAX_MEM)) { R.sem_unmaps++; o->params.unmapMemory.status = NV_OK; return; }
        R.unmaps++; o->params.unmapMemory.status = NV_OK; return;
    }
}
static unsigned d_get_rm_ops(void *p)
{
    nvidia_modeset_rm_ops_t *o = p;
    if (strcmp(o->version_string, NVGA_RM_VERSION)) return NV_ERR_GENERIC;
    o->alloc_stack = d_alloc_stack; o->free_stack = d_free_stack; o->enumerate_gpus = d_enum;
    o->open_gpu = d_open; o->close_gpu = d_close; o->op = d_op;
    return NV_OK;
}
static void *TASK_A = (void *) 0xa000, *TASK_B = (void *) 0xb000;
static int d_client_owner(unsigned h, int *conn, void **task, unsigned *pid)
{ if (h == 0xc1d0aaaa) { *conn = 3; *task = TASK_A; *pid = 77; return 0; } if (h == 0xc1d0eeee) return -7; return -2; }
static int d_conn_owner(int c, void **task, unsigned *pid) { if (c == 3) { *task = TASK_A; *pid = 77; return 0; } return -2; }

static unsigned char SYS[48 << 20];
static unsigned sys_calls;
static uint32_t s_copy(void *ctx, uint64_t cookie, uint64_t off, volatile void *va, uint64_t n, int to_vram)
{
    (void) ctx; (void) cookie; sys_calls++;
    if (to_vram) memcpy((void *) va, SYS + off, n); else memcpy(SYS + off, (const void *) va, n);
    return 0;
}
static uint64_t s_now(void *ctx) { (void) ctx; return 1; }

static struct nvg_rm_ptrs PTRS = { .abi = NVG_RM_PTRS_ABI, .size = sizeof(struct nvg_rm_ptrs), .version = NVGA_RM_VERSION,
                                   .get_rm_ops = d_get_rm_ops, .client_owner = d_client_owner, .conn_owner = d_conn_owner };
static struct nvga_rm_sys SYSI = { .copy = s_copy, .now_ns = s_now };
static struct nvga_rm RM;

static void test_open_close(void)
{
    reset();
    CHECK(nvga_rm_open(&RM, &PTRS, 0, 0x2d, 0, 0, &SYSI) == NV_OK);
    CHECK(RM.gpu_id == GPU_ID && RM.h_client == KCLIENT && R.opened == 1 && R.stacks == 1 && R.objects == 2);
    CHECK(RM.h_device && RM.h_subdevice && RM.h_device != RM.h_subdevice);
    nvga_rm_close(&RM);
    CHECK(R.client_freed == 1 && R.closed == 1 && R.stacks == 0 && RM.h_client == 0);

    /* wrong version, no GPU at that slot, device failure: everything made is undone */
    struct nvg_rm_ptrs bad = PTRS; bad.version = "620.70.05";
    CHECK(nvga_rm_open(&RM, &bad, 0, 0x2d, 0, 0, &SYSI) == NV_ERR_NOT_SUPPORTED);
    bad = PTRS; bad.abi = 2;
    CHECK(nvga_rm_open(&RM, &bad, 0, 0x2d, 0, 0, &SYSI) == NV_ERR_NOT_SUPPORTED);
    reset();
    CHECK(nvga_rm_open(&RM, &PTRS, 0, 0x2e, 0, 0, &SYSI) == NV_ERR_INVALID_DEVICE);
    CHECK(R.stacks == 0 && R.opened == 0);
    reset(); R.fail_alloc_class = NV20_SUBDEVICE_0;
    CHECK(nvga_rm_open(&RM, &PTRS, 0, 0x2d, 0, 0, &SYSI) == NV_ERR_NO_MEMORY);
    CHECK(R.client_freed == 1 && R.closed == R.opened && R.stacks == 0);
}

static void test_memory(void)
{
    reset();
    CHECK(nvga_rm_open(&RM, &PTRS, 0, 0x2d, 0, 0, &SYSI) == NV_OK);
    struct nvga_backend be; nvga_rm_backend(&RM, &be);
    CHECK(be.client == KCLIENT && be.ctx == &RM);
    uint32_t h = 0; uint64_t got = 0;
    CHECK(be.vram_alloc(be.ctx, 1920 * 1080 * 4, NVGA_LAYOUT_PITCH, &h, &got) == NV_OK);
    CHECK(h && got == ((1920ull * 1080 * 4 + 0xffff) & ~0xffffull));
    CHECK(R.last_mem_parent == RM.h_device && R.last_mem.size == got && R.last_mem.type == NVOS32_TYPE_IMAGE);
    CHECK(FLD_TEST_DRF(OS32, _ATTR, _FORMAT, _PITCH, R.last_mem.attr));
    CHECK(FLD_TEST_DRF(OS32, _ATTR, _LOCATION, _VIDMEM, R.last_mem.attr));
    CHECK(R.last_mem.flags & NVOS32_ALLOC_FLAGS_NO_SCANOUT);
    uint32_t h2 = 0;
    CHECK(be.vram_alloc(be.ctx, 4096, NVGA_LAYOUT_BLOCK_LINEAR, &h2, &got) == NV_ERR_NOT_SUPPORTED && h2 == 0);

    /* share and revoke: the RM share policy for that one client, DUP right only */
    CHECK(be.share(be.ctx, h, 0xc1d0aaaa, 1) == NV_OK);
    CHECK(R.last_share.hClient == KCLIENT && R.last_share.hObject == h);
    CHECK(R.last_share.sharePolicy.target == 0xc1d0aaaa && R.last_share.sharePolicy.type == RS_SHARE_TYPE_CLIENT);
    CHECK(R.last_share.sharePolicy.action == RS_SHARE_ACTION_FLAG_COMPOSE && RS_ACCESS_MASK_TEST(&R.last_share.sharePolicy.accessMask, RS_ACCESS_DUP_OBJECT));
    CHECK(be.share(be.ctx, h, 0xc1d0aaaa, 0) == NV_OK && R.last_share.sharePolicy.action == (RS_SHARE_ACTION_FLAG_COMPOSE | RS_SHARE_ACTION_FLAG_REVOKE));
    CHECK(be.share(be.ctx, 0x1234, 0xc1d0aaaa, 1) == NV_ERR_INVALID_OBJECT_HANDLE);

    /* ownership */
    CHECK(be.client_of_task(be.ctx, 0xc1d0aaaa, (uint64_t) (uintptr_t) TASK_A) == 1);
    CHECK(be.client_of_task(be.ctx, 0xc1d0aaaa, (uint64_t) (uintptr_t) TASK_B) == 0);
    CHECK(be.client_of_task(be.ctx, 0xc1d0eeee, (uint64_t) (uintptr_t) TASK_A) == 0);   /* E2BIG: not proven */
    CHECK(be.fd_of_task(be.ctx, 3, (uint64_t) (uintptr_t) TASK_A) == 1 && be.fd_of_task(be.ctx, 4, (uint64_t) (uintptr_t) TASK_A) == 0);
    /* export to fd (as NVKMS KAPI's ExportMemory): NV0000 OS_UNIX_EXPORT_OBJECT_TO_FD on NVGA's client, the memory
       under its device; unknown memory and a negative fd never reach the RM, and the RM's refusal comes back */
    CHECK(be.export_fd(be.ctx, h, 5) == NV_OK && R.exports == 1);
    CHECK(R.export_client == KCLIENT && R.export_object == KCLIENT);
    CHECK(R.last_export.fd == 5 && R.last_export.flags == 0 && R.last_export.object.type == NV0000_CTRL_OS_UNIX_EXPORT_OBJECT_TYPE_RM);
    CHECK(R.last_export.object.data.rmObject.hDevice == RM.h_device && R.last_export.object.data.rmObject.hParent == RM.h_device);
    CHECK(R.last_export.object.data.rmObject.hObject == h);
    CHECK(be.export_fd(be.ctx, 0x1234, 5) == NV_ERR_INVALID_ARGUMENT && be.export_fd(be.ctx, h, -1) == NV_ERR_INVALID_ARGUMENT);
    CHECK(R.exports == 1);
    R.fail_export = NV_ERR_INVALID_ARGUMENT;
    CHECK(be.export_fd(be.ctx, h, 6) == NV_ERR_INVALID_ARGUMENT && R.exports == 2 && RM.last_status == NV_ERR_INVALID_ARGUMENT);
    R.fail_export = 0;

    /* page-on and page-off of 40 MiB: three BAR1 windows (16+16+8), each unmapped, data round-trips */
    uint32_t big = 0;
    CHECK(be.vram_alloc(be.ctx, 40u << 20, NVGA_LAYOUT_PITCH, &big, &got) == NV_OK);
    for (unsigned i = 0; i < (40u << 20); i++) SYS[i] = (unsigned char) (i * 7 + 3);
    R.maps = R.unmaps = 0; sys_calls = 0;
    CHECK(be.copy(be.ctx, big, 0x5000, 40u << 20, 1) == NV_OK);
    CHECK(R.maps == 3 && R.unmaps == 3 && sys_calls == 3);
    CHECK(R.map_off[0] == 0 && R.map_off[1] == (16u << 20) && R.map_off[2] == (32u << 20) && R.map_len[2] == (8u << 20));
    CHECK(be.copy(be.ctx, big, 0x5000, 41u << 20, 1) == NV_ERR_INVALID_ARGUMENT);   /* beyond the allocation */
    /* a BAR1 map failure in the middle: the error comes back, every window mapped so far was unmapped */
    R.maps = R.unmaps = 0; R.fail_map_at = 1;
    CHECK(be.copy(be.ctx, big, 0x5000, 40u << 20, 0) == NV_ERR_NO_MEMORY && R.unmaps == 1);
    R.fail_map_at = ~0u;

    unsigned live = R.objects;
    be.vram_free(be.ctx, big);
    CHECK(R.objects == live - 1);
    be.vram_free(be.ctx, big);                     /* twice: unknown handle, nothing freed */
    CHECK(R.objects == live - 1);
    nvga_rm_close(&RM);                            /* frees h too */
    CHECK(R.client_freed == 1 && R.stacks == 0);
}

static void test_core_grant(void)
{
    /* one grant end to end: nvga core on this backend */
    reset();
    CHECK(nvga_rm_open(&RM, &PTRS, 0, 0x2d, 0, 0, &SYSI) == NV_OK);
    struct nvga_backend be; nvga_rm_backend(&RM, &be);
    static struct nvga g; static struct nvga_plane t[8];
    nvga_init(&g, &be, t, 8, 1ull << 30);
    struct nvga_plane_desc d = { .width = 1920, .height = 1080, .bytes_per_row = 7680, .format = 0x42475241,
                                 .bytes = 1920 * 1080 * 4, .layout = NVGA_LAYOUT_PITCH };
    CHECK(nvga_plane_add(&g, 9, 0, (uint64_t) (uintptr_t) TASK_A, &d, 0x5000) == NVGA_ST_OK);
    struct nvga_surf_share r = { .version = NVGA_SURF_SHARE_VERSION, .surface = 9, .plane = 0, .client = 0xc1d0aaaa, .size = d.bytes };
    nvga_grant(&g, (uint64_t) (uintptr_t) TASK_A, 1, &r);
    CHECK(r.status == NVGA_ST_OK && r.source_client == KCLIENT && r.source_memory);
    CHECK(R.last_share.sharePolicy.target == 0xc1d0aaaa && R.maps >= 1 && R.maps == R.unmaps);
    /* a client that is not the task's is refused before any RM call */
    NVOS57_PARAMETERS before = R.last_share;
    struct nvga_surf_share r2 = r; r2.client = 0xc1d0bbbb; r2.status = 0;
    nvga_grant(&g, (uint64_t) (uintptr_t) TASK_A, 1, &r2);
    CHECK(r2.status != NVGA_ST_OK && memcmp(&before, &R.last_share, sizeof before) == 0);
    nvga_plane_remove(&g, 9, 0);
    nvga_rm_close(&RM);
    CHECK(R.stacks == 0 && R.client_freed == 1);
}

static void test_semaphores(void)
{
    /* no layout from the RM: holds cannot reference anything */
    reset();
    CHECK(nvga_rm_open(&RM, &PTRS, 0, 0x2d, 0, 0, &SYSI) == NV_OK);
    struct nvga_backend be; nvga_rm_backend(&RM, &be);
    uint32_t ref = 0; uint64_t v = 0;
    CHECK(RM.sem_stride == 0 && be.sem_ref(be.ctx, 0xc1d0aaaa, 0x77, 0, &ref) == NV_ERR_NOT_SUPPORTED && R.dups == 0);
    nvga_rm_close(&RM);

    /* 64-bit semaphores: entry 300 of a 16-byte stride sits on the second page, at 0x2c0 */
    reset(); R.sem_layout_size = 16;
    CHECK(nvga_rm_open(&RM, &PTRS, 0, 0x2d, 0, 0, &SYSI) == NV_OK);
    nvga_rm_backend(&RM, &be);
    CHECK(RM.sem_stride == 16);
    CHECK(be.sem_ref(be.ctx, 0xc1d0aaaa, 0x77, 300, &ref) == NV_OK && ref);
    CHECK(R.dup_parent == RM.h_subdevice && R.dup_src_client == 0xc1d0aaaa && R.dup_src_obj == 0x77 && R.sem_maps == 1);
    *(uint64_t *) (R.semmem[0] + 300 * 16) = 0x0000123400000005ull;
    CHECK(be.sem_read(be.ctx, ref, &v) == NV_OK && v == 0x0000123400000005ull);
    *(uint64_t *) (R.semmem[0] + 300 * 16) = 0x0000123400000009ull;
    CHECK(be.sem_read(be.ctx, ref, &v) == NV_OK && v == 0x0000123400000009ull);
    R.nfreed = 0;
    be.sem_unref(be.ctx, ref);
    CHECK(R.sem_unmaps == 1 && R.nfreed == 2 && IS_MEM(R.freed[0], SEM_MEM) && R.freed[1] == R.dup_new);
    CHECK(be.sem_read(be.ctx, ref, &v) == NV_ERR_INVALID_ARGUMENT);
    be.sem_unref(be.ctx, ref);                      /* twice: nothing */
    CHECK(R.nfreed == 2);

    /* 32-bit semaphores: the max-submitted word extends the value; wrap handled as nvidia-drm does */
    R.sem_has_max = 1; RM.sem_max_off = 8;
    CHECK(be.sem_ref(be.ctx, 0xc1d0aaaa, 0x78, 2, &ref) == NV_OK && R.sem_maps == 3);
    *(uint32_t *) (R.semmem[0] + 2 * 16) = 5;
    *(uint64_t *) (R.semmem[1] + 2 * 16 + 8) = 0x0000000200000003ull;   /* max low 3 < 5: the value is a previous epoch */
    CHECK(be.sem_read(be.ctx, ref, &v) == NV_OK && v == 0x0000000100000005ull);
    *(uint64_t *) (R.semmem[1] + 2 * 16 + 8) = 0x0000000200000007ull;
    CHECK(be.sem_read(be.ctx, ref, &v) == NV_OK && v == 0x0000000200000005ull);

    /* a DUP the RM refuses (the writer's object is not a semaphore surface, or the client is gone) */
    uint32_t ref2 = 0, dups = R.dups;
    R.fail_dup = 1;
    CHECK(be.sem_ref(be.ctx, 0xc1d0aaaa, 0x79, 0, &ref2) == NV_ERR_INSUFFICIENT_PERMISSIONS && ref2 == 0 && R.dups == dups + 1);
    R.fail_dup = 0;
    /* a map that fails: everything referenced so far is released */
    R.nfreed = 0; unsigned um = R.sem_unmaps;
    CHECK(be.sem_ref(be.ctx, 0xc1d0aaaa, 0x7a, 1000, &ref2) == NV_ERR_INVALID_LIMIT);   /* 16000: past the double's 8 KiB */
    CHECK(R.nfreed == 3 && R.sem_unmaps == um);
    /* close releases the 32-bit entry still referenced: two unmaps, max, mem, surface */
    R.nfreed = 0; um = R.sem_unmaps;
    nvga_rm_close(&RM);
    CHECK(R.sem_unmaps == um + 2 && R.nfreed >= 4 && IS_MEM(R.freed[0], MAX_MEM) && IS_MEM(R.freed[1], SEM_MEM));
    CHECK(R.client_freed == 1 && R.stacks == 0);
}

static void test_semaphore_fd(void)
{
    /* NVGA_HOLD_ARM_FD: the writer's timeline, exported to its RMT connection 7, imported under NVGA's subdevice */
    reset(); R.sem_layout_size = 16;
    CHECK(nvga_rm_open(&RM, &PTRS, 0, 0x2d, 0, 0, &SYSI) == NV_OK);
    struct nvga_backend be; nvga_rm_backend(&RM, &be);
    uint32_t ref = 0; uint64_t v = 0;
    CHECK(be.sem_ref_fd != 0);
    CHECK(be.sem_ref_fd(be.ctx, -1, 0, &ref) == NV_ERR_INVALID_ARGUMENT && R.imports == 0);
    CHECK(be.sem_ref_fd(be.ctx, 7, 0, &ref) == NV_ERR_INVALID_ARGUMENT && R.imports == 1 && ref == 0);   /* nothing exported */

    R.import_fd = 7; R.import_class = NV_SEMAPHORE_SURFACE;
    unsigned live = R.objects;
    CHECK(be.sem_ref_fd(be.ctx, 7, 3, &ref) == NV_OK && ref);
    CHECK(R.import_parent == RM.h_subdevice && R.imported && R.dups == 0 && R.sem_maps == 1);
    CHECK(R.objects == live + 2);                    /* the surface and its memory */
    *(uint64_t *) (R.semmem[0] + 3 * 16) = 42;
    CHECK(be.sem_read(be.ctx, ref, &v) == NV_OK && v == 42);
    R.nfreed = 0;
    be.sem_unref(be.ctx, ref);
    CHECK(R.nfreed == 2 && IS_MEM(R.freed[0], SEM_MEM) && R.freed[1] == R.imported && R.objects == live);

    /* something else exported to the fd (a memory, a channel): freed again, NVGA_ST_UNSUPPORTED, nothing kept */
    R.import_class = 0x3e;                           /* NV01_MEMORY_SYSTEM */
    R.nfreed = 0; ref = 0;
    CHECK(be.sem_ref_fd(be.ctx, 7, 0, &ref) == NVGA_ST_UNSUPPORTED && ref == 0);
    CHECK(R.nfreed == 1 && R.freed[0] == R.imported && R.objects == live);
    /* the slot it would have used is free: the next import gets it */
    R.import_class = NV_SEMAPHORE_SURFACE;
    CHECK(be.sem_ref_fd(be.ctx, 7, 0, &ref) == NV_OK && ref == 1);
    nvga_rm_close(&RM);
    CHECK(R.client_freed == 1 && R.stacks == 0);

    /* no semaphore-surface layout: no import at all */
    reset();
    CHECK(nvga_rm_open(&RM, &PTRS, 0, 0x2d, 0, 0, &SYSI) == NV_OK);
    nvga_rm_backend(&RM, &be);
    R.import_fd = 7; R.import_class = NV_SEMAPHORE_SURFACE;
    CHECK(be.sem_ref_fd(be.ctx, 7, 0, &ref) == NV_ERR_NOT_SUPPORTED && R.imports == 0);
    nvga_rm_close(&RM);
}

static void test_semaphore_share(void)
{
    /* A5: holds on the same semaphore (same timeline, same index) share one entry and one sem_ref */
    reset(); R.sem_layout_size = 16;
    CHECK(nvga_rm_open(&RM, &PTRS, 0, 0x2d, 0, 0, &SYSI) == NV_OK);
    struct nvga_backend be; nvga_rm_backend(&RM, &be);
    uint32_t a = 0, b = 0, c = 0, d = 0, e = 0; uint64_t v = 0;
    unsigned live = R.objects;
    CHECK(be.sem_ref(be.ctx, 0xc1d0aaaa, 0x77, 4, &a) == NV_OK && a && R.dupq == 0 && R.sem_maps == 1);
    R.nfreed = 0;
    CHECK(be.sem_ref(be.ctx, 0xc1d0aaaa, 0x77, 4, &b) == NV_OK && b == a);
    CHECK(R.dupq == 1 && R.sem_maps == 1 && R.nfreed == 2 && IS_MEM(R.freed[0], SEM_MEM) && R.objects == live + 2);
    /* another index of the same surface, another surface at the same index: entries of their own */
    CHECK(be.sem_ref(be.ctx, 0xc1d0aaaa, 0x77, 5, &c) == NV_OK && c != a && R.sem_maps == 2);
    CHECK(be.sem_ref(be.ctx, 0xc1d0aaaa, 0x78, 4, &d) == NV_OK && d != a && d != c && R.sem_maps == 3);
    /* the writer freed 0x77 and got the handle again for another surface: not the old entry */
    R.gen = 1;
    CHECK(be.sem_ref(be.ctx, 0xc1d0aaaa, 0x77, 4, &e) == NV_OK && e != a && R.sem_maps == 4);
    R.gen = 0;
    /* the shared entry goes only with its last hold */
    *(uint64_t *) (R.semmem[0] + 4 * 16) = 11;
    R.nfreed = 0;
    be.sem_unref(be.ctx, a);
    CHECK(R.nfreed == 0 && be.sem_read(be.ctx, b, &v) == NV_OK && v == 11);
    be.sem_unref(be.ctx, b);
    CHECK(R.nfreed == 2 && be.sem_read(be.ctx, a, &v) == NV_ERR_INVALID_ARGUMENT);
    /* a query the RM refuses: no sharing, a new entry (never a guess) */
    R.fail_dupq = 1;
    CHECK(be.sem_ref(be.ctx, 0xc1d0aaaa, 0x78, 4, &a) == NV_OK && a != d);
    R.fail_dupq = 0;
    be.sem_unref(be.ctx, a); be.sem_unref(be.ctx, c); be.sem_unref(be.ctx, d); be.sem_unref(be.ctx, e);
    CHECK(R.objects == live);

    /* P5: the family's events retain the entry past its holds; it goes with the last reference, whichever it is */
    CHECK(be.sem_ref(be.ctx, 0xc1d0aaaa, 0x77, 4, &a) == NV_OK && a);
    CHECK(nvga_rm_sem_retain(&RM, a) == NV_OK && RM.sem[a - 1].refs == 2);
    CHECK(nvga_rm_sem_retain(&RM, 0) == NV_ERR_INVALID_ARGUMENT && nvga_rm_sem_retain(&RM, NVGA_RM_MAX_SEM + 1) == NV_ERR_INVALID_ARGUMENT);
    R.nfreed = 0;
    be.sem_unref(be.ctx, a);                        /* the hold goes: the event's reference keeps it mapped */
    CHECK(R.nfreed == 0 && be.sem_read(be.ctx, a, &v) == NV_OK);
    nvga_rm_sem_unref(&RM, a);                      /* the last one */
    CHECK(R.nfreed == 2 && R.objects == live && be.sem_read(be.ctx, a, &v) == NV_ERR_INVALID_ARGUMENT);
    CHECK(nvga_rm_sem_retain(&RM, a) == NV_ERR_INVALID_ARGUMENT);   /* a freed entry is not revived */
    nvga_rm_sem_unref(&RM, a);                      /* nor freed twice */
    CHECK(R.nfreed == 2 && R.objects == live);
    /* the other order: the event lets go first, the hold keeps it */
    CHECK(be.sem_ref(be.ctx, 0xc1d0aaaa, 0x77, 4, &a) == NV_OK && nvga_rm_sem_retain(&RM, a) == NV_OK);
    nvga_rm_sem_unref(&RM, a);
    CHECK(be.sem_read(be.ctx, a, &v) == NV_OK);
    be.sem_unref(be.ctx, a);
    CHECK(R.objects == live && RM.sem[a - 1].h_surface == 0);

    /* ARM_FD: the same timeline exported once and armed every frame keeps its sem_ref; the import goes again */
    R.import_fd = 7; R.import_class = NV_SEMAPHORE_SURFACE; R.import_src = 0x900;
    CHECK(be.sem_ref_fd(be.ctx, 7, 2, &a) == NV_OK && a);
    unsigned imports = R.imports, maps = R.sem_maps;
    R.nfreed = 0;
    CHECK(be.sem_ref_fd(be.ctx, 7, 2, &b) == NV_OK && b == a && R.imports == imports + 1 && R.sem_maps == maps);
    CHECK(R.nfreed == 2 && R.objects == live + 2);
    /* and a hold through the client handle on the same surface shares it too */
    R.dup_src_obj = 0;
    CHECK(be.sem_ref(be.ctx, 0xc1d0aaaa, 0x900, 2, &c) == NV_OK && c == a);
    be.sem_unref(be.ctx, a); be.sem_unref(be.ctx, b);
    CHECK(R.objects == live + 2);
    be.sem_unref(be.ctx, c);
    CHECK(R.objects == live);
    nvga_rm_close(&RM);
    CHECK(R.client_freed == 1 && R.stacks == 0);
}

static void test_adopt(void)
{
    /* A5: NVKMS's scanout memory (another kernel client) taken into NVGA's table by DUP under NVGA's device */
    reset();
    CHECK(nvga_rm_open(&RM, &PTRS, 0, 0x2d, 0, 0, &SYSI) == NV_OK);
    struct nvga_backend be; nvga_rm_backend(&RM, &be);
    uint32_t h = 0;
    unsigned live = R.objects;
    CHECK(nvga_rm_adopt(&RM, 0xc1d0cafe, 0xbeef0001, 8u << 20, &h) == NV_OK && h);
    CHECK(R.dups == 1 && R.dup_client == KCLIENT && R.dup_parent == RM.h_device);
    CHECK(R.dup_src_client == 0xc1d0cafe && R.dup_src_obj == 0xbeef0001 && R.dup_new == h && (h >> 16) == 0x4e47u);
    CHECK(R.objects == live + 1);
    /* in the table: share and BAR1 copies work on it, bounded by the bytes given */
    CHECK(be.share(be.ctx, h, 0xc1d0aaaa, 1) == NV_OK && R.last_share.hObject == h);
    for (unsigned i = 0; i < (8u << 20); i++) SYS[i] = (unsigned char) (i * 13 + 1);
    CHECK(be.copy(be.ctx, h, 0x5000, 8u << 20, 1) == NV_OK);
    CHECK(be.copy(be.ctx, h, 0x5000, (8u << 20) + 4096, 1) == NV_ERR_INVALID_ARGUMENT);
    /* vram_free frees the duplicate under NVGA's device, once */
    R.nfreed = 0;
    be.vram_free(be.ctx, h);
    CHECK(R.nfreed == 1 && R.freed[0] == h && R.free_parent == RM.h_device && R.objects == live);
    be.vram_free(be.ctx, h);
    CHECK(R.nfreed == 1);
    /* a DUP the RM refuses: its status, nothing in the table */
    R.fail_dup = 1; h = 0;
    CHECK(nvga_rm_adopt(&RM, 0xc1d0cafe, 0xbeef0002, 4096, &h) == NV_ERR_INSUFFICIENT_PERMISSIONS && h == 0);
    CHECK(RM.last_status == NV_ERR_INSUFFICIENT_PERMISSIONS);
    R.fail_dup = 0;
    /* a full table: refused before any RM call */
    for (uint32_t i = 0; i < NVGA_RM_MAX_MEM; i++) RM.mem[i].handle = 0x7000 + i;
    RM.mem_hw = NVGA_RM_MAX_MEM;
    unsigned dups = R.dups;
    CHECK(nvga_rm_adopt(&RM, 0xc1d0cafe, 0xbeef0003, 4096, &h) == NV_ERR_INSUFFICIENT_RESOURCES && R.dups == dups);
    for (uint32_t i = 0; i < NVGA_RM_MAX_MEM; i++) RM.mem[i].handle = 0;
    RM.mem_hw = 0;
    nvga_rm_close(&RM);
    CHECK(R.client_freed == 1 && R.stacks == 0);
}

static void test_handle_taken(void)
{
    /* the 16-bit handle counter wraps onto live objects (K1 28-dic, 68 min up: every bind refused 0x19): next handle */
    reset();
    CHECK(nvga_rm_open(&RM, &PTRS, 0, 0x2d, 0, 0, &SYSI) == NV_OK);
    struct nvga_backend be; nvga_rm_backend(&RM, &be);
    uint32_t h = 0; uint64_t got = 0;
    R.taken = 3;
    CHECK(be.vram_alloc(be.ctx, 1u << 20, NVGA_LAYOUT_PITCH, &h, &got) == NV_OK && h && R.taken == 0);
    R.taken = 3; h = 0;
    CHECK(nvga_rm_adopt(&RM, 0xc1d0cafe, 0xbeef0001, 4096, &h) == NV_OK && h && R.dup_new == h);
    nvga_rm_close(&RM);
}

int main(void)
{
    test_open_close();
    test_memory();
    test_core_grant();
    test_semaphores();
    test_semaphore_fd();
    test_semaphore_share();
    test_adopt();
    test_handle_taken();
    printf("nvga rm: %d/%d checks passed\n", checks - fails, checks);
    return fails != 0;
}
