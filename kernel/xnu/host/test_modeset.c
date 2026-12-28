/*
 * NVGDisplay boundary in NVGRM (nvxnu_modeset.c): nvidia_get_rm_ops and the modeset hooks, compared with
 * kernel-open/nvidia/nv-modeset-interface.c and nvidia_dev_get/put of 620.70.06. Runs on a GPU test_device.c
 * probed with init-on-probe off, so the first open starts it. Nothing simulates a GPU or the RM: rm_* are the
 * harness's recorders.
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
#include <stdio.h>
#include <string.h>

NV_STATUS nvidia_get_rm_ops(nvidia_modeset_rm_ops_t *rm_ops);
void nvxnu_modeset_probe(nvxnu_gpu_t *g);
void nvxnu_modeset_remove(NvU32 gpu_id);
void nvxnu_test_modeset(int *pass, int *fail, void *device);
int  nvxnu_test_ext_clients(void);  /* test_rmt.c's recorder of rm_set_external_kernel_client_count */

/* Test-only recorder for the RM's kernel RMAPI entry (nv-kernel.o's on Linux). */
static int rmapi_ops;
void (*nvxnu_test_rmapi_hook)(void *ops_cmd);  /* test_ddc.c answers its controls here */
void NV_API_CALL rm_kernel_rmapi_op(nvidia_stack_t *sp, void *ops_cmd)
{
    (void)sp;
    rmapi_ops++;
    if (nvxnu_test_rmapi_hook != NULL)
        nvxnu_test_rmapi_hook(ops_cmd);
}

static nv_gpu_info_t probed;
static int probes, removes;
static NvU32 removed_id;
static void cb_suspend(NvU32 id) { (void)id; }
static void cb_resume(NvU32 id) { (void)id; }
static void cb_remove(NvU32 id) { removes++; removed_id = id; }
static void cb_probe(const nv_gpu_info_t *info) { probes++; probed = *info; }
static const nvidia_modeset_callbacks_t cbs = { cb_suspend, cb_resume, cb_remove, cb_probe };

#define M_CHECK(cond, what) do { if (cond) (*pass)++; else { (*fail)++; printf("FAIL %s:%d %s\n", __FILE__, __LINE__, what); } } while (0)

void nvxnu_test_modeset(int *pass, int *fail, void *device)
{
    nvxnu_gpu_t *g = device;
    nvidia_modeset_rm_ops_t ops;
    nv_gpu_info_t info[NV_MAX_GPUS];
    nvidia_modeset_stack_ptr sp = (nvidia_modeset_stack_ptr)0x1;
    NvU32 n;

    memset(&ops, 0, sizeof(ops));
    ops.version_string = "580.95.05";
    M_CHECK(nvidia_get_rm_ops(&ops) == NV_ERR_GENERIC && strcmp(ops.version_string, NV_VERSION_STRING) == 0,
            "another release is refused and told ours");
    M_CHECK(ops.op == NULL, "nothing filled on a mismatch");
    memset(&ops, 0, sizeof(ops));
    ops.version_string = NV_VERSION_STRING;
    M_CHECK(nvidia_get_rm_ops(&ops) == NV_OK, "same release");
    M_CHECK(ops.op != NULL && ops.system_info.allow_write_combining == NV_TRUE,
            "op set (the RM's kernel RMAPI, inside the ISR fence); write combining allowed, as Linux");
    M_CHECK(ops.alloc_stack(&sp) == 0 && sp == NULL, "no alternate stack on x86_64: NULL with success");
    ops.free_stack(sp);
    {
        nvidia_kernel_rmapi_ops_t free_op = { .op = NV01_FREE }, ctrl_op = { .op = NV04_CONTROL };

        ops.op(NULL, &free_op);
        ops.op(NULL, &ctrl_op);
    }
    M_CHECK(rmapi_ops == 2, "op reaches the RM, fenced or not");

    M_CHECK(ops.set_callbacks(NULL) < 0, "clearing callbacks never set is refused");
    M_CHECK(ops.set_callbacks(&cbs) == 0, "callbacks set");
    M_CHECK(ops.set_callbacks(&cbs) < 0, "setting twice is refused");

    n = ops.enumerate_gpus(info);
    M_CHECK(n == 1 && info[0].gpu_id == g->nv.gpu_id && info[0].os_device_ptr == g->os_device &&
            info[0].pci_info.bus == g->nv.pci_info.bus && !info[0].needs_numa_setup,
            "the probed GPU is enumerated with its id, PCI location and IOPCIDevice");

    M_CHECK(ops.open_gpu(g->nv.gpu_id ^ 0xffffu, NULL, NV_FALSE) == -NVXNU_ENODEV, "unknown gpu_id: ENODEV");
    M_CHECK(ops.open_gpu(g->nv.gpu_id, NULL, NV_FALSE) == 0, "open_gpu starts the GPU (first open)");
    M_CHECK(g->usage_count == 1 && nvxnu_test_ext_clients() == 1 && (g->nv.flags & NV_FLAG_INITIALIZED),
            "one open and one external kernel client, as nvidia_dev_get");
    M_CHECK(ops.open_gpu(g->nv.gpu_id, NULL, NV_TRUE) == 0 && g->usage_count == 2 && nvxnu_test_ext_clients() == 1,
            "reset-aware open does not count an external client");
    ops.close_gpu(g->nv.gpu_id, NULL, NV_TRUE);
    ops.close_gpu(g->nv.gpu_id, NULL, NV_FALSE);
    M_CHECK(g->usage_count == 0 && nvxnu_test_ext_clients() == 0, "closes balance the opens");

    nvxnu_modeset_probe(g);
    M_CHECK(probes == 1 && probed.gpu_id == g->nv.gpu_id && probed.os_device_ptr == g->os_device,
            "probe hook hands NVKMS the GPU");
    nvxnu_modeset_remove(g->nv.gpu_id);
    M_CHECK(removes == 1 && removed_id == g->nv.gpu_id, "remove hook hands NVKMS the gpu_id");

    M_CHECK(ops.set_callbacks(NULL) == 0, "callbacks cleared");
    nvxnu_modeset_probe(g);
    M_CHECK(probes == 1, "no hook once cleared");
}
