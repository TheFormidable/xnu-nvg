/* SPDX-License-Identifier: Apache-2.0
 * NVGGL internals shared by nvggl.c (forwarders, log) and nvggl_nvidia.c (E4b-1, macOS only). */
#ifndef NVGGL_INT_H
#define NVGGL_INT_H
__attribute__((visibility("hidden"), format(printf, 1, 2))) void nvggl_log(const char *fmt, ...);
/* after Apple's gldAttachDrawable / gldUpdateDispatch: take or refresh the current CGL context's GL table */
__attribute__((visibility("hidden"))) void nvggl_nv_after_update(const char *why_called);
/* before Apple's gldFlushContext: NVIDIA's frame into Apple's drawable */
__attribute__((visibility("hidden"))) void nvggl_nv_flush(void);
#endif
