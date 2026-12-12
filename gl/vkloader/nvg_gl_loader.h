/* SPDX-License-Identifier: Apache-2.0
 *
 * NVGGL Vulkan entry for Zink (design: gl/docs/00-diseno-gl-zink.md, GL1).
 *
 * Mesa's Zink opens `libvulkan.1.dylib` and resolves vkGetInstanceProcAddr in it. On this stack there is no Khronos
 * loader and no ICD manifest: the one Vulkan driver is NVIDIA's proprietary ICD, reached in process through NGI
 * (include/nvg_api.h, nvg_runtime_vk). This library is that `libvulkan.1.dylib`: it exports the loader entry points
 * Zink asks for and answers them from the driver, nothing else.
 *
 * Rules (the same as NGI's): no fallback (if the runtime does not open, every entry reports it and nothing picks
 * another driver), no layers, no capability invented (extensions, versions and functions are the driver's own; the
 * only things this file decides are the loader-level facts below), no emulation.
 *
 * Loader-level facts, as the Khronos loader would answer for a single ICD:
 *   - vkEnumerateInstanceLayerProperties: zero layers; a layer name anywhere is VK_ERROR_LAYER_NOT_PRESENT.
 *   - vkEnumerateInstanceVersion: the driver's, or 1.0 when the driver has none (a Vulkan 1.0 ICD).
 *   - everything else is the driver's function pointer, unwrapped (no dispatch trampolines).
 *
 * The Vulkan types are declared by this library itself (LP64 layouts, checked by _Static_assert) so that it builds
 * without vulkan.h. Do not include vulkan.h in a file that includes this one. */
#ifndef NVG_GL_LOADER_H
#define NVG_GL_LOADER_H
#include <stddef.h>
#include <stdint.h>

/* What the runtime gives: the driver's vkGetInstanceProcAddr (nvg_vk_entry.get_instance_proc_addr). */
typedef struct nvg_gl_icd {
    void *(*get_instance_proc_addr)(uint64_t instance, const char *name);  /* as nvg_vk_entry: handle as integer */
} nvg_gl_icd;

/* Opens the runtime. Returns 0 and fills *out, or non-zero with the reason in why. Called at most once. */
typedef int (*nvg_gl_provider)(nvg_gl_icd *out, char *why, size_t why_len);

/* Set before the first Vulkan call (a constructor in nvg_gl_loader_ngi.c does it; tests set a double). NULL clears. */
void nvg_gl_loader_set_provider(nvg_gl_provider p);
/* Why the entry points fail, or "" when they work. Valid until the next call that changes state. */
const char *nvg_gl_loader_error(void);
/* Tests only: forget the provider's result so the next call asks again. */
void nvg_gl_loader_reset_for_test(void);

/* Exported Vulkan entry points (the ones Zink resolves from libvulkan; everything else goes through the first). */
#define NVG_GL_EXPORT __attribute__((visibility("default")))
NVG_GL_EXPORT void *vkGetInstanceProcAddr(void *instance, const char *name);
NVG_GL_EXPORT void *vkGetDeviceProcAddr(void *device, const char *name);
NVG_GL_EXPORT int32_t vkEnumerateInstanceVersion(uint32_t *version);
NVG_GL_EXPORT int32_t vkEnumerateInstanceExtensionProperties(const char *layer, uint32_t *count, void *props);
NVG_GL_EXPORT int32_t vkEnumerateInstanceLayerProperties(uint32_t *count, void *props);
NVG_GL_EXPORT int32_t vkCreateInstance(const void *create_info, const void *allocator, void **instance);
#endif
