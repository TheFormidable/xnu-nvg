/*
 * NVGFramebuffer: kmod entry points (IOKit does the work through the personality).
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include <mach/mach_types.h>
#include <mach/kmod.h>

#ifndef NVGFB_BUNDLE_ID
#error NVGFB_BUNDLE_ID must be defined by build_kext.sh
#endif

kern_return_t nvgfb_kmod_start(kmod_info_t *ki, void *d);
kern_return_t nvgfb_kmod_stop(kmod_info_t *ki, void *d);
kern_return_t nvgfb_kmod_start(kmod_info_t *ki, void *d) { (void)ki; (void)d; return KERN_SUCCESS; }
kern_return_t nvgfb_kmod_stop(kmod_info_t *ki, void *d) { (void)ki; (void)d; return KERN_SUCCESS; }

KMOD_EXPLICIT_DECL(NVGFB_BUNDLE_ID, NVGFB_VERSION, nvgfb_kmod_start, nvgfb_kmod_stop)
__private_extern__ kmod_start_func_t *_realmain = nvgfb_kmod_start;
__private_extern__ kmod_stop_func_t *_antimain = nvgfb_kmod_stop;
__private_extern__ int _kext_apple_cc = __APPLE_CC__;
