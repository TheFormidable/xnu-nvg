/* SPDX-License-Identifier: GPL-3.0-only
 * NVGA A8 §8.1 (2508c38b:docs/historico/diseno/NVGA-A8-sala-limpia.md): XnuNvgRM's "nvgRmNewClient", which lets NVGAccelerator open
 * RMT clients for processes whose sandbox cannot open XnuNvgRM itself (games from the App Store, XPC shader
 * compilers). The client is the same XnuNvgRMT, with the same validations; only who instantiates it changes.
 *
 *   rm->callPlatformFunction("nvgRmNewClient", wait, task, (void *)(uintptr_t)kind, IOUserClient **out, securityID)
 *
 * The decision is plain C so host/test_rmt_new.c tests it as is; nvxnu_service.cpp does what it answers.
 */
#ifndef NVXNU_RMT_NEW_H
#define NVXNU_RMT_NEW_H

#define NVG_RM_NEW_CLIENT_FUNCTION "nvgRmNewClient"

#ifdef __cplusplus
extern "C" {
#endif

enum nvxnu_rmt_new_answer {
    NVXNU_RMT_NEW_CREATE = 0,      /* make the XnuNvgRMT: initWithTask, then remember the XnuNvgRM (retained) */
    NVXNU_RMT_NEW_BAD_ARGUMENT,    /* kIOReturnBadArgument, nothing done (NVGA's start probes the call so) */
    NVXNU_RMT_NEW_NOT_READY,       /* kIOReturnNotReady, nothing done */
};

/* In this order:
 *  1. no output pointer                            -> BAD_ARGUMENT (the probe; answered even while starting or stopping)
 *  2. no task, or a kind XnuNvgRMT does not know   -> BAD_ARGUMENT (0 control, 1 device, as its initWithTask)
 *  3. the service is stopping                      -> NOT_READY
 *  4. a device client while no device is probed    -> NOT_READY (XnuNvgRMT::start would refuse it anyway)
 *  5. otherwise                                    -> CREATE */
enum nvxnu_rmt_new_answer nvxnu_rmt_new_decide(const void *out, const void *task, unsigned long kind, int stopping,
                                               int device_probed);

#ifdef __cplusplus
}
#endif
#endif
