/* SPDX-License-Identifier: Apache-2.0
 * The default provider of libvulkan.1.dylib: the NGI runtime of this process (one per process, shared with NVGMetal,
 * CUDA and NGX: include/nvg_api.h). Linked only into the dylib, never into the host test. */
#include "../../include/nvg_api.h"
#include "../../include/nvg_binding_abi.h"
#include "nvg_gl_loader.h"
#include <stdio.h>

static nvg_runtime *g_rt;

static int open_runtime(nvg_gl_icd *out, char *why, size_t why_len) {
    nvg_runtime_open_info oi = {{NVG_STRUCT_RUNTIME_OPEN_INFO, sizeof oi}, NVG_API_VERSION, NVG_BINDING_ABI_VERSION, 0, 0, "nvggl"};
    nvg_result r = nvg_runtime_open(&oi, &g_rt);
    if (r != NVG_OK) { snprintf(why, why_len, "nvg_runtime_open: %d: %s", r, nvg_runtime_error(NULL)); return 1; }
    nvg_vk_entry ve = {{NVG_STRUCT_VK_ENTRY, sizeof ve}, 0, 0, 0};
    if ((r = nvg_runtime_vk(g_rt, &ve)) != NVG_OK || !ve.get_instance_proc_addr) {
        snprintf(why, why_len, "nvg_runtime_vk: %d: %s", r, nvg_runtime_error(g_rt));
        return 1;
    }
    out->get_instance_proc_addr = ve.get_instance_proc_addr;
    return 0;
}

__attribute__((constructor)) static void nvg_gl_register(void) { nvg_gl_loader_set_provider(open_runtime); }
