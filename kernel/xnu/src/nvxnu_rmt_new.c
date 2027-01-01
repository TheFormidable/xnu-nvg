/* SPDX-License-Identifier: GPL-3.0-only
 * NVGA A8 §8.1: the decision of XnuNvgRM's "nvgRmNewClient" (include/nvxnu_rmt_new.h). No NVIDIA or Apple header.
 */
#include "nvxnu_rmt_new.h"

#define RMT_KIND_DEVICE 1ul  /* as nvxnu_userclient.cpp and include/rmt_abi.h; 0 is control */
#define RMT_KIND_UVM    2ul  /* not an RMT client: nvxnu_uvm_service.cpp's */

enum nvxnu_rmt_new_answer nvxnu_rmt_new_decide(const void *out, const void *task, unsigned long kind, int stopping,
                                               int device_probed)
{
    if (out == 0)
        return NVXNU_RMT_NEW_BAD_ARGUMENT;
    if (task == 0 || kind > RMT_KIND_UVM)
        return NVXNU_RMT_NEW_BAD_ARGUMENT;
    if (stopping)
        return NVXNU_RMT_NEW_NOT_READY;
    if (kind == RMT_KIND_DEVICE && !device_probed)
        return NVXNU_RMT_NEW_NOT_READY;
    return kind == RMT_KIND_UVM ? NVXNU_RMT_NEW_CREATE_UVM : NVXNU_RMT_NEW_CREATE;
}
