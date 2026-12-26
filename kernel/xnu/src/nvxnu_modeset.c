/*
 * XNU layer for NVIDIA's RM: the boundary NVKMS (NVGDisplay, kernel/display) uses to reach the RM.
 *
 * Follows kernel-open/nvidia/nv-modeset-interface.c and nvidia_dev_get/nvidia_dev_put of nv.c (620.70.06), read
 * for the behaviour, not copied. NVGDisplay is a separate kext that links against this one (D-D2, D-D4 in
 * 2508c38b:docs/historico/diseno/D0-D1-nvgdisplay.md): nvidia_get_rm_ops is the only entry point it needs from the RM side,
 * as nvidia-modeset.ko needs only that export from nvidia.ko.
 *
 * Differences with Linux, on purpose:
 * - No NUMA onlining on macOS: needs_numa_setup is always false (Linux: numa status neither disabled nor online).
 * - No alternate kernel stacks on x86_64: alloc_stack gives NULL with success, as nv_kmem_cache_alloc_stack does
 *   on Linux x86_64, and the rest of this layer passes NULL as the stack to every rm_* call.
 *
 * The probe/remove/suspend/resume hooks are plain functions; nvxnu_device.c calls nvxnu_modeset_probe after
 * rm_notify_gpu_addition and nvxnu_modeset_remove at the start of remove, where nv-pci.c calls them.
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include "os-interface.h"
#include "nv.h"
#include "nvUnixVersion.h"
#include "nv-kernel-rmapi-ops.h"
#include "kernel-open/common/inc/nv-modeset-interface.h"
#include "nvxnu_internal.h"
#include "nvxnu_state.h"
#include "nvxnu_glue.h"

NV_STATUS nvidia_get_rm_ops(nvidia_modeset_rm_ops_t *rm_ops);
void nvxnu_modeset_probe(nvxnu_gpu_t *g);
void nvxnu_modeset_remove(NvU32 gpu_id);
void nvxnu_modeset_suspend(NvU32 gpu_id);
void nvxnu_modeset_resume(NvU32 gpu_id);

static const nvidia_modeset_callbacks_t *volatile callbacks;

static int alloc_stack(nvidia_modeset_stack_ptr *sp)
{
    *sp = NULL;
    return 0;
}

static void free_stack(nvidia_modeset_stack_ptr sp)
{
    (void)sp;
}

static int set_callbacks(const nvidia_modeset_callbacks_t *cb)
{
    /* As Linux: registering twice, or clearing what was never set, is refused. */
    if ((callbacks != NULL && cb != NULL) || (callbacks == NULL && cb == NULL))
        return -NVXNU_EINVAL;
    callbacks = cb;
    return 0;
}

static void gpu_info_of(nvxnu_gpu_t *g, nv_gpu_info_t *info)
{
    nv_state_t *nv = &g->nv;

    os_mem_set(info, 0, sizeof(*info));
    info->gpu_id = nv->gpu_id;
    info->pci_info.domain = nv->pci_info.domain;
    info->pci_info.bus = nv->pci_info.bus;
    info->pci_info.slot = nv->pci_info.slot;
    info->pci_info.function = nv->pci_info.function;
    info->needs_numa_setup = NV_FALSE;
    info->os_device_ptr = g->os_device;   /* the IOPCIDevice: NVGDisplay matches its nub by it */
    info->is_soc_disp = NV_IS_SOC_DISPLAY_DEVICE(nv) ? NV_TRUE : NV_FALSE;
}

static void fill_one(nvxnu_gpu_t *g, void *ctx, NvU32 i)
{
    gpu_info_of(g, &((nv_gpu_info_t *)ctx)[i]);
}

static void count_one(nvxnu_gpu_t *g, void *ctx, NvU32 i)
{
    (void)g; (void)ctx; (void)i;
}

static NvU32 enumerate_gpus(nv_gpu_info_t *gpu_info)
{
    /* gpu_info has NV_MAX_GPUS entries. As Linux: more GPUs than that is a warning and a count of 0. */
    if (nvxnu_gpus_each(count_one, NULL, 0xffffffffu) > NV_MAX_GPUS) {
        nv_printf(NV_DBG_WARNINGS, "NVRM: More than %d GPUs found.\n", NV_MAX_GPUS);
        return 0;
    }
    return nvxnu_gpus_each(fill_one, gpu_info, NV_MAX_GPUS);
}

/* nvidia_dev_get: what opening /dev/nvidiaN is, for a kernel client. 0 or a negative errno. */
static int open_gpu(NvU32 gpu_id, nvidia_modeset_stack_ptr sp, NvBool reset_aware)
{
    nvxnu_gpu_t *g = nvxnu_gpu_by_id(gpu_id);
    int rc;

    (void)sp;
    if (g == NULL)
        return -NVXNU_ENODEV;
    rc = nvxnu_device_open(g);
    if (rc == 0 && !reset_aware &&
        rm_set_external_kernel_client_count(NULL, &g->nv, NV_TRUE) != NV_OK)
        nv_printf(NV_DBG_ERRORS, "NVRM: GPU %08x: external kernel client count not raised\n", gpu_id);
    return rc;
}

static void close_gpu(NvU32 gpu_id, nvidia_modeset_stack_ptr sp, NvBool reset_aware)
{
    nvxnu_gpu_t *g = nvxnu_gpu_by_id(gpu_id);

    (void)sp;
    if (g == NULL)
        return;
    nvxnu_device_close(g);
    if (!reset_aware && rm_set_external_kernel_client_count(NULL, &g->nv, NV_FALSE) != NV_OK)
        nv_printf(NV_DBG_ERRORS, "NVRM: GPU %08x: external kernel client count not lowered\n", gpu_id);
}

/* rm_kernel_rmapi_op (nv-kernel.o on Linux); the calls that add or drop objects go inside the ISR fence, like the
 * same calls from a process (nvxnu_rmt.c) */
static void NV_API_CALL kernel_rmapi_op(nvidia_stack_t *sp, void *ops_cmd)
{
    const NvU32 op = ((const nvidia_kernel_rmapi_ops_t *)ops_cmd)->op;
    const NvBool fence = op == NV01_FREE || op == NV01_ALLOC_MEMORY || op == NV04_ALLOC || op == NV04_VID_HEAP_CONTROL ||
                         op == NV04_ALLOC_CONTEXT_DMA || op == NV04_DUP_OBJECT || op == NV04_SHARE;

    if (fence)
        nvxnu_isr_fence_enter();
    rm_kernel_rmapi_op(sp, ops_cmd);
    if (fence)
        nvxnu_isr_fence_exit();
}

NV_STATUS nvidia_get_rm_ops(nvidia_modeset_rm_ops_t *rm_ops)
{
    const nvidia_modeset_rm_ops_t local = {
        .version_string = NV_VERSION_STRING,
        .system_info    = { .allow_write_combining = NV_FALSE },
        .alloc_stack    = alloc_stack,
        .free_stack     = free_stack,
        .enumerate_gpus = enumerate_gpus,
        .open_gpu       = open_gpu,
        .close_gpu      = close_gpu,
        .op             = kernel_rmapi_op,      /* the RM's own kernel RMAPI entry, inside the ISR fence */
        .set_callbacks  = set_callbacks,
    };
    const char *a = rm_ops->version_string, *b = NV_VERSION_STRING;

    while (a != NULL && *a != '\0' && *a == *b) {
        a++;
        b++;
    }
    if (a == NULL || *a != *b) {
        rm_ops->version_string = NV_VERSION_STRING;
        return NV_ERR_GENERIC;
    }
    *rm_ops = local;
    /* As Linux 620.70.06: write combining of video memory is allowed for NVKMS (x86_64 PAT). */
    rm_ops->system_info.allow_write_combining = NV_TRUE;
    return NV_OK;
}

void nvxnu_modeset_probe(nvxnu_gpu_t *g)
{
    const nvidia_modeset_callbacks_t *cb = callbacks;

    if (cb != NULL && cb->probe != NULL) {
        nv_gpu_info_t info;

        gpu_info_of(g, &info);
        cb->probe(&info);
    }
}

void nvxnu_modeset_remove(NvU32 gpu_id)
{
    const nvidia_modeset_callbacks_t *cb = callbacks;

    if (cb != NULL && cb->remove != NULL)
        cb->remove(gpu_id);
}

void nvxnu_modeset_suspend(NvU32 gpu_id)
{
    const nvidia_modeset_callbacks_t *cb = callbacks;

    if (cb != NULL)
        cb->suspend(gpu_id);
}

void nvxnu_modeset_resume(NvU32 gpu_id)
{
    const nvidia_modeset_callbacks_t *cb = callbacks;

    if (cb != NULL)
        cb->resume(gpu_id);
}
