/*
 * I2C adapters for the RM and DDC/CI transfers for NVGFramebuffer (audit PB13, include/nvg_ddc.h).
 *
 * At init the RM registers one OS adapter per I2C port and per DP connector (RmI2cAddGpuPorts): it keeps whatever
 * nv_i2c_add_adapter returns and later finds the adapter by comparing that value, so the value only has to be unique
 * and non-NULL within one GPU. Linux returns its i2c_adapter; here it is the port number + 1, which is also the RM's
 * ddcPortId for that port. rm_i2c_transfer then does the transfer itself (its locks, DP AUX or the I2C engine).
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include "os-interface.h"
#include "nv.h"
#include "nv-kernel-rmapi-ops.h"
#include "ctrl/ctrl0073/ctrl0073specific.h"
#include "nvxnu_internal.h"
#include "nvxnu_state.h"
#include "nvxnu_kpi.h"
#include "nvg_ddc.h"

static NvBool ddc_enabled(void)
{
    return nvxnu_kpi_boot_int(NVG_DDC_OFF_ARG, 1) != 0;
}

void *NV_API_CALL nv_i2c_add_adapter(nv_state_t *nv, NvU32 port)
{
    (void)nv;
    if (!ddc_enabled() || port >= 0xffffu)
        return NULL;     /* as Linux without CONFIG_I2C */
    return (void *)(NvUPtr)(port + 1u);
}

void NV_API_CALL nv_i2c_del_adapter(nv_state_t *nv, void *data) { (void)nv; (void)data; }
void NV_API_CALL nv_i2c_unregister_clients(nv_state_t *nv)      { (void)nv; }

static int fail(struct nvg_ddc_req *r, NV_STATUS s)
{
    r->status = s;
    return -1;
}

int nvxnu_ddc_transfer(struct nvg_ddc_req *r)
{
    NV0073_CTRL_SPECIFIC_GET_I2C_PORTID_PARAMS pid;
    nvidia_kernel_rmapi_ops_t ops;
    nvxnu_gpu_t *g;
    nv_state_t *nv;

    if (r == NULL)
        return -1;
    if (r->abi != NVG_DDC_ABI || !nvg_ddc_allowed(r->addr7, r->op, r->len))
        return fail(r, NV_ERR_INVALID_ARGUMENT);
    if (!ddc_enabled())
        return fail(r, NV_ERR_NOT_SUPPORTED);
    g = nvxnu_gpu_by_id(r->gpu_id);
    if (g == NULL)
        return fail(r, NV_ERR_OBJECT_NOT_FOUND);
    nv = &g->nv;
    if (nv->rmapi.hClient == 0 || nv->rmapi.hDisp == 0)
        return fail(r, NV_ERR_INVALID_STATE);   /* the RM has not started the GPU, or it has no display */

    __builtin_memset(&pid, 0, sizeof(pid));
    pid.displayId = r->display_id;
    __builtin_memset(&ops, 0, sizeof(ops));
    ops.op = NV04_CONTROL;
    ops.params.control.hClient = nv->rmapi.hClient;
    ops.params.control.hObject = nv->rmapi.hDisp;
    ops.params.control.cmd = NV0073_CTRL_CMD_SPECIFIC_GET_I2C_PORTID;
    ops.params.control.params = (NvP64)(NvUPtr)&pid;
    ops.params.control.paramsSize = sizeof(pid);
    rm_kernel_rmapi_op(NULL, &ops);
    if (ops.params.control.status != NV_OK)
        return fail(r, ops.params.control.status);
    if (pid.ddcPortId == NV0073_CTRL_SPECIFIC_I2C_PORT_NONE)
        return fail(r, NV_ERR_OBJECT_NOT_FOUND);

    r->status = rm_i2c_transfer(NULL, nv, (void *)(NvUPtr)pid.ddcPortId,
                                r->op == NVG_DDC_WRITE ? NV_I2C_CMD_WRITE : NV_I2C_CMD_READ,
                                (NvU8)r->addr7, 0, r->len, r->data);
    return r->status == NV_OK ? 0 : -1;
}
