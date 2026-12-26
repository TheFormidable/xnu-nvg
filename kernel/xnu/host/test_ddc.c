/*
 * DDC/CI in NVGRM (src/nvxnu_ddc.c, include/nvg_ddc.h, audit PB13), on the GPU test_device.c probed. rm_i2c_transfer
 * and the GET_I2C_PORTID control are the harness's recorders: nothing simulates the bus.
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include "os-interface.h"
#include "nv.h"
#include "nv-kernel-rmapi-ops.h"
#include "ctrl/ctrl0073/ctrl0073specific.h"
#include "nvxnu_internal.h"
#include "nvxnu_state.h"
#include "nvg_ddc.h"
#include <stdio.h>
#include <string.h>

void nvxnu_test_ddc(int *pass, int *fail, void *device);
extern void (*nvxnu_test_rmapi_hook)(void *ops_cmd);
extern int nvxnu_host_ddc;

static NvU32 port_of_display, ctrl_status, ctrls;
static NvU32 seen_display;
static void portid(void *p)
{
    nvidia_kernel_rmapi_ops_t *o = p;
    NV0073_CTRL_SPECIFIC_GET_I2C_PORTID_PARAMS *q;

    if (o->op != NV04_CONTROL || o->params.control.cmd != NV0073_CTRL_CMD_SPECIFIC_GET_I2C_PORTID)
        return;
    ctrls++;
    q = (NV0073_CTRL_SPECIFIC_GET_I2C_PORTID_PARAMS *)(NvUPtr)o->params.control.params;
    seen_display = q->displayId;
    q->ddcPortId = port_of_display;
    o->params.control.status = ctrl_status;
}

static int xfers;
static void *xfer_cookie;
static nv_i2c_cmd_t xfer_type;
static NvU8 xfer_addr;
static NvU32 xfer_len;
static NV_STATUS xfer_status;
NV_STATUS NV_API_CALL rm_i2c_transfer(nvidia_stack_t *sp, nv_state_t *nv, void *ad, nv_i2c_cmd_t type, NvU8 addr,
                                      NvU8 cmd, NvU32 len, NvU8 *data)
{
    (void)sp; (void)nv; (void)cmd;
    xfers++; xfer_cookie = ad; xfer_type = type; xfer_addr = addr; xfer_len = len;
    if (type == NV_I2C_CMD_READ && len > 0)
        data[0] = 0x6e;
    return xfer_status;
}

#define D_CHECK(cond, what) do { if (cond) (*pass)++; else { (*fail)++; printf("FAIL %s:%d %s\n", __FILE__, __LINE__, what); } } while (0)

static struct nvg_ddc_req req(NvU32 gpu, unsigned op, unsigned addr7, unsigned len)
{
    struct nvg_ddc_req r;

    memset(&r, 0, sizeof(r));
    r.abi = NVG_DDC_ABI; r.gpu_id = gpu; r.display_id = 0x100; r.op = op; r.addr7 = addr7; r.len = len;
    return r;
}

void nvxnu_test_ddc(int *pass, int *fail, void *device)
{
    nvxnu_gpu_t *g = device;
    const NvHandle hc = g->nv.rmapi.hClient, hd = g->nv.rmapi.hDisp;
    const unsigned char reply[] = { 0x6e, 0x88, 0x02, 0x00, 0x10, 0x00, 0x00, 0x64, 0x00, 0x32, 0xaa, 0xbb, 0xcc };
    struct nvg_ddc_req r;
    NvU32 gpu;
    int published;

    /* header rules */
    D_CHECK(nvg_ddc_allowed(0x37, NVG_DDC_WRITE, 5) && nvg_ddc_allowed(0x37, NVG_DDC_READ, NVG_DDC_MAX), "DDC/CI both ways");
    D_CHECK(nvg_ddc_allowed(0x50, NVG_DDC_READ, 128) && nvg_ddc_allowed(0x50, NVG_DDC_WRITE, 1), "EDID read and its offset");
    D_CHECK(!nvg_ddc_allowed(0x50, NVG_DDC_WRITE, 2), "no EEPROM programming");
    D_CHECK(!nvg_ddc_allowed(0x3a, NVG_DDC_READ, 1) && !nvg_ddc_allowed(0x37, NVG_DDC_READ, 0) &&
            !nvg_ddc_allowed(0x37, NVG_DDC_READ, NVG_DDC_MAX + 1) && !nvg_ddc_allowed(0x37, 3, 1), "the rest refused");
    D_CHECK(nvg_ddc_addr7(0x6e, 0) == 0x37 && nvg_ddc_addr7(0x6f, 1) == 0x37 && nvg_ddc_addr7(0x6f, 0) == 0 &&
            nvg_ddc_addr7(0x6e, 1) == 0, "8-bit addresses and their direction");
    D_CHECK(nvg_ddc_reply_len(reply, sizeof(reply)) == 11 && nvg_ddc_reply_len(reply, 2) == 2, "framed reply length");
    D_CHECK(nvg_ddc_delay_ms(0) == 40 && nvg_ddc_delay_ms(100000000ull) == 100 && nvg_ddc_delay_ms(9000000000ull) == 500,
            "reply delay 40..500 ms");

    /* adapters for the RM: unique, non-NULL cookies equal to ddcPortId; none with nvgddc=0 */
    D_CHECK(nv_i2c_add_adapter(&g->nv, 0) == (void *)1 && nv_i2c_add_adapter(&g->nv, 6) == (void *)7, "cookie = port + 1");
    nvxnu_host_ddc = 0;
    D_CHECK(nv_i2c_add_adapter(&g->nv, 6) == NULL, "nvgddc=0: as Linux without I2C");
    r = req(g->nv.gpu_id, NVG_DDC_READ, 0x37, 4);
    D_CHECK(nvxnu_ddc_transfer(&r) == -1 && r.status == NV_ERR_NOT_SUPPORTED, "nvgddc=0: no transfer");
    nvxnu_host_ddc = -1;

    /* transfers */
    D_CHECK(nvxnu_ddc_transfer(NULL) == -1, "NULL request");
    r = req(g->nv.gpu_id, NVG_DDC_WRITE, 0x50, 2);
    D_CHECK(nvxnu_ddc_transfer(&r) == -1 && r.status == NV_ERR_INVALID_ARGUMENT, "refused before the RM");
    r = req(g->nv.gpu_id, NVG_DDC_READ, 0x37, 4); r.abi = 99;
    D_CHECK(nvxnu_ddc_transfer(&r) == -1 && r.status == NV_ERR_INVALID_ARGUMENT, "another ABI");
    gpu = g->nv.gpu_id;
    published = nvxnu_gpu_by_id(gpu) == g;
    r = req(gpu ^ 0x5a5a, NVG_DDC_READ, 0x37, 4);
    D_CHECK(nvxnu_gpu_by_id(gpu ^ 0x5a5a) != NULL || (nvxnu_ddc_transfer(&r) == -1 && r.status == NV_ERR_OBJECT_NOT_FOUND),
            "unknown GPU");
    if (!published) {
        printf("test_ddc: the probed GPU is not listed by id; RM path not exercised\n");
        return;
    }
    nvxnu_test_rmapi_hook = portid;
    g->nv.rmapi.hClient = 0; g->nv.rmapi.hDisp = 0;
    r = req(gpu, NVG_DDC_READ, 0x37, 4);
    D_CHECK(nvxnu_ddc_transfer(&r) == -1 && r.status == NV_ERR_INVALID_STATE && ctrls == 0, "RM not started: no call");
    g->nv.rmapi.hClient = 0xc1d00001; g->nv.rmapi.hDisp = 0xbeef0073;

    ctrl_status = NV_ERR_INVALID_ARGUMENT; port_of_display = 3;
    r = req(gpu, NVG_DDC_READ, 0x37, 4);
    D_CHECK(nvxnu_ddc_transfer(&r) == -1 && r.status == NV_ERR_INVALID_ARGUMENT && xfers == 0, "the RM's refusal is passed on");
    ctrl_status = NV_OK; port_of_display = NV0073_CTRL_SPECIFIC_I2C_PORT_NONE;
    D_CHECK(nvxnu_ddc_transfer(&r) == -1 && r.status == NV_ERR_OBJECT_NOT_FOUND && xfers == 0, "display without DDC");

    port_of_display = 3; xfer_status = NV_OK;
    r = req(gpu, NVG_DDC_READ, 0x37, 4);
    D_CHECK(nvxnu_ddc_transfer(&r) == 0 && r.status == NV_OK && xfers == 1 && seen_display == 0x100, "read done by the RM");
    D_CHECK(xfer_cookie == nv_i2c_add_adapter(&g->nv, 2) && xfer_type == NV_I2C_CMD_READ && xfer_addr == 0x37 &&
            xfer_len == 4 && r.data[0] == 0x6e, "on the adapter the RM registered for that port");
    r = req(gpu, NVG_DDC_WRITE, 0x37, 7);
    D_CHECK(nvxnu_ddc_transfer(&r) == 0 && xfer_type == NV_I2C_CMD_WRITE && xfer_len == 7, "write");
    xfer_status = NV_ERR_GENERIC;
    D_CHECK(nvxnu_ddc_transfer(&r) == -1 && r.status == NV_ERR_GENERIC, "a failed transfer says so");

    nvxnu_test_rmapi_hook = NULL;
    g->nv.rmapi.hClient = hc; g->nv.rmapi.hDisp = hd;
}
