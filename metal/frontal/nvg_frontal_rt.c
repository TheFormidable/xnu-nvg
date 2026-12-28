/* SPDX-License-Identifier: GPL-3.0-only */
/* NVGMetal frontal: the runtime through NGI (nvg_frontal.h). */
#include "nvg_frontal.h"
#include <stdio.h>
#include "nvg_api.h"
#include "nvg_binding_abi.h"

int nvg_frontal_runtime_open(const char *app, void **runtime, PFN_vkGetInstanceProcAddr *gipa, void **glv_lookup,
                             void **compiler_interface, char *why, size_t why_len)
{
    nvg_runtime *rt = NULL;
    nvg_runtime_open_info oi = { { NVG_STRUCT_RUNTIME_OPEN_INFO, sizeof oi }, NVG_API_VERSION, NVG_BINDING_ABI_VERSION, 0, 0, app };
    nvg_result r = nvg_runtime_open(&oi, &rt);
    if (r) { snprintf(why, why_len, "the runtime refused (%d): %s", r, nvg_runtime_error(NULL)); return -1; }
    nvg_vk_entry ve = { { NVG_STRUCT_VK_ENTRY, sizeof ve }, 0, 0, NULL };
    nvg_compiler_entry ce = { { NVG_STRUCT_COMPILER_ENTRY, sizeof ce }, NULL, NULL };
    if ((r = nvg_runtime_vk(rt, &ve))) { snprintf(why, why_len, "no Vulkan entry (%d)", r); nvg_runtime_close(rt); return -1; }
    if ((r = nvg_runtime_compiler(rt, &ce))) { snprintf(why, why_len, "%s", nvg_runtime_error(rt)); nvg_runtime_close(rt); return -1; }
    *runtime = rt;
    *gipa = (PFN_vkGetInstanceProcAddr)(void *)ve.get_instance_proc_addr;
    *glv_lookup = (void *)ce.glv_lookup;
    *compiler_interface = (void *)ce.compiler_interface;
    return 0;
}

void nvg_frontal_runtime_close(void *runtime) { nvg_runtime_close(runtime); }

void *nvg_frontal_runtime_symbol(void *runtime, const char *name) { return nvg_runtime_backend_symbol(runtime, name); }

/* B5: the facade's remap of the app's old CPU address onto a rebuilt device's mapping, or NULL (an older runtime) */
nvg_frontal_cpu_rebind_fn nvg_frontal_runtime_cpu_rebind(void *runtime)
{
    nvg_rebuild_entry e = { { NVG_STRUCT_REBUILD_ENTRY, sizeof e }, NULL, NULL, NULL, NULL, NULL };
    return runtime && nvg_runtime_rebuild(runtime, &e) == NVG_OK ? e.cpu_rebind : NULL;
}
void nvg_frontal_runtime_cpu_hold(void *runtime, int (**hold)(uint64_t, uint64_t, int), int (**unbind)(uint64_t, uint64_t))
{
    nvg_rebuild_entry e = { { NVG_STRUCT_REBUILD_ENTRY, sizeof e }, NULL, NULL, NULL, NULL, NULL };
    int ok = runtime && nvg_runtime_rebuild(runtime, &e) == NVG_OK;
    *hold = ok ? e.cpu_hold : NULL;
    *unbind = ok && e.cpu_hold ? e.cpu_unbind : NULL;   /* together: an alias is only tracked where it can be replaced */
}
void nvg_frontal_runtime_fd_ops(void *runtime, int (**dup_fn)(int), int (**close_fn)(int))
{
    nvg_rebuild_entry e = { { NVG_STRUCT_REBUILD_ENTRY, sizeof e }, NULL, NULL, NULL, NULL, NULL };
    int ok = runtime && nvg_runtime_rebuild(runtime, &e) == NVG_OK;
    *dup_fn = ok ? e.fd_dup : NULL;
    *close_fn = ok ? e.fd_close : NULL;
}
