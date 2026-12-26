/* NVGDisplay: BAR1 mapping table for NVGFramebuffer (nvgd_fb.c), started and stopped with the module.
 * SPDX-License-Identifier: GPL-3.0-only */
#ifndef NVGD_FB_H
#define NVGD_FB_H
#include "nvtypes.h"
int    nvgd_fb_init(void);
void   nvgd_fb_fini(void);
NvU32  nvgd_fb_live(void);
#if defined(NVGD_HOST_TEST)
struct NvKmsKapiFunctionsTable;
/* Host harness only: replace the KAPI calls the table makes, to check its bookkeeping without an RM. */
void nvgd_fb_test_set_kapi(const struct NvKmsKapiFunctionsTable *t);
#endif
#endif
