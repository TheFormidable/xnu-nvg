/* SPDX-License-Identifier: GPL-3.0-only
 * NVGA A8 §8.1: the decision of XnuNvgRM's "nvgRmNewClient" (include/nvxnu_rmt_new.h). No NVIDIA or Apple header.
 */
#include "nvxnu_rmt_new.h"

#define RMT_KIND_CONTROL 0ul  /* as nvxnu_userclient.cpp and include/rmt_abi.h */
#define RMT_KIND_DEVICE  1ul

enum nvxnu_rmt_new_answer nvxnu_rmt_new_decide(const void *out, const void *task, unsigned long kind, int stopping,
                                               int device_probed)
{
    if (out == 0)
        return NVXNU_RMT_NEW_BAD_ARGUMENT;
    if (task == 0 || (kind != RMT_KIND_CONTROL && kind != RMT_KIND_DEVICE))
        return NVXNU_RMT_NEW_BAD_ARGUMENT;
    if (stopping)
        return NVXNU_RMT_NEW_NOT_READY;
    if (kind == RMT_KIND_DEVICE && !device_probed)
        return NVXNU_RMT_NEW_NOT_READY;
    return NVXNU_RMT_NEW_CREATE;
}
