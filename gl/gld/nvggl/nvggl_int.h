/* SPDX-License-Identifier: GPL-3.0-only
 * NVGGL internals of nvggl.c (forwarders, log). The NVIDIA takeover (nvggl_nvidia.c) is a dylib of its own,
 * libnvggl_nv.dylib, reached through dlsym: nvggl_nv_init(log, present), nvggl_nv_after_update(name), nvggl_nv_flush(). */
#ifndef NVGGL_INT_H
#define NVGGL_INT_H
__attribute__((visibility("hidden"), format(printf, 1, 2))) void nvggl_log(const char *fmt, ...);
#endif
