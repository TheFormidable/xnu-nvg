/* RM client shared by the K1 probes (k1alloc, k1ladder, k1perf) and uvmprobe: the escapes go through the xnvg-v1
 * RMT adapter, in Linux's order. Audit row PC7: one copy instead of four.
 * The including file defines K1RM_HANDLE_BASE (first handle it allocates) and, before including, the headers for
 * NVOS00/54/64 and rmt_abi.h. Returns: 0, a transport errno (> 0), or minus the RM status. */
#ifndef K1RM_H
#define K1RM_H
#include <string.h>

#ifndef NV01_ROOT_CLIENT_CLASS
#define NV01_ROOT_CLIENT_CLASS 0x41u
#endif
#ifndef K1RM_HANDLE_BASE
#error "define K1RM_HANDLE_BASE before including k1rm.h"
#endif

static const struct rmt_adapter *A;
static struct rmt_io_ctx F;
static uint32_t h_next = K1RM_HANDLE_BASE;

static int esc(uintptr_t c, uint32_t e, void *arg, size_t size) {
    F.status = 0;
    return A->rm(&F, c, e, arg, size);
}
static __attribute__((unused)) int rm_alloc(uintptr_t c, NvHandle client, NvHandle parent, NvHandle *obj, NvU32 cls,
                                            void *params, NvU32 size) {
    NVOS64_PARAMETERS p;
    memset(&p, 0, sizeof p);
    p.hRoot = client;
    p.hObjectParent = parent;
    p.hObjectNew = *obj ? *obj : (cls == NV01_ROOT_CLIENT_CLASS ? 0 : h_next++);
    p.hClass = cls;
    p.pAllocParms = NV_PTR_TO_NvP64(params);
    p.paramsSize = size;
    int rc = esc(c, NV_ESC_RM_ALLOC, &p, sizeof p);
    if (rc) return rc;
    if (p.status) return -(int)p.status;
    *obj = p.hObjectNew;
    return 0;
}
static __attribute__((unused)) int rm_free(uintptr_t c, NvHandle client, NvHandle parent, NvHandle obj) {
    NVOS00_PARAMETERS p = { .hRoot = client, .hObjectParent = parent, .hObjectOld = obj };
    int rc = esc(c, NV_ESC_RM_FREE, &p, sizeof p);
    return rc ? rc : (p.status ? -(int)p.status : 0);
}
/* Transport errno as the return value, the RM's status in *status (0 when the transport failed). */
static __attribute__((unused)) int rm_ctrl_status(uintptr_t c, NvHandle client, NvHandle obj, NvU32 cmd, void *params,
                                                  NvU32 size, NvU32 *status) {
    NVOS54_PARAMETERS p;
    memset(&p, 0, sizeof p);
    p.hClient = client;
    p.hObject = obj;
    p.cmd = cmd;
    p.params = NV_PTR_TO_NvP64(params);
    p.paramsSize = size;
    int rc = esc(c, NV_ESC_RM_CONTROL, &p, sizeof p);
    *status = rc ? 0 : p.status;
    return rc;
}
#endif
