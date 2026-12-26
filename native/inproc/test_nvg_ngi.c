/* SPDX-License-Identifier: GPL-3.0-only
 *
 * Test of the NGI v1 first slice (nvg_ngi.c).
 *   Any host:  the refusal paths (bad struct, NGI or binding ABI mismatch, missing facade) return the right code and say
 *              why. Nothing here pretends to be a driver.
 *   macOS with NVG_RUNTIME_LIB=<libnvg_vulkan.dylib>: also opens the real facade and checks identity and caps against
 *              the driver (one NVIDIA device, Vulkan >= 1.3, the extensions NVGMetal's design depends on).
 * Output: NGI_TEST PASS checks=N failures=0 (exit 0) or the failing checks (exit 1). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "nvg_api.h"
#include "nvg_binding_abi.h"

static int checks, failures;
#define CHECK(cond, ...) do { checks++; if (!(cond)) { failures++; printf("FAIL %s:%d ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static nvg_runtime_open_info info(void) {
    nvg_runtime_open_info i = { { NVG_STRUCT_RUNTIME_OPEN_INFO, sizeof i }, NVG_API_VERSION, NVG_BINDING_ABI_VERSION,
                                NVG_OPEN_STRICT, 0, "test_nvg_ngi" };
    return i;
}

int main(void) {
    const char *real = getenv("NVG_RUNTIME_LIB");
    nvg_runtime *rt = (nvg_runtime *)1;
    nvg_runtime_open_info i = info();

    i.h.type = NVG_STRUCT_CAPS;
    CHECK(nvg_runtime_open(&i, &rt) < 0, "wrong struct type accepted");
    i = info(); i.api_version = (NVG_API_VERSION_MAJOR + 1) << 16;
    CHECK(nvg_runtime_open(&i, &rt) == NVG_E_ABI_MISMATCH && rt == NULL, "NGI major mismatch accepted");
    i = info(); i.binding_abi = 0x10000;
    CHECK(nvg_runtime_open(&i, &rt) == NVG_E_ABI_MISMATCH, "binding ABI v1 accepted");
    CHECK(strstr(nvg_runtime_error(NULL), "binding") != NULL, "error text does not name the binding ABI: %s", nvg_runtime_error(NULL));

    setenv("NVG_RUNTIME_LIB", "/nonexistent/libnvg_vulkan.dylib", 1);
    i = info();
    CHECK(nvg_runtime_open(&i, &rt) == NVG_E_REFUSED && rt == NULL, "missing facade not refused");
    CHECK(strstr(nvg_runtime_error(NULL), "dlopen") != NULL, "error text does not name dlopen: %s", nvg_runtime_error(NULL));

    if (real && *real) {
        setenv("NVG_RUNTIME_LIB", real, 1);
        i = info();
        nvg_result r = nvg_runtime_open(&i, &rt);
        CHECK(r == NVG_OK, "open of the real facade: %d %s", r, nvg_runtime_error(NULL));
        if (r == NVG_OK) {
            nvg_identity id; memset(&id, 0, sizeof id); id.h = (nvg_header){ NVG_STRUCT_IDENTITY, sizeof id };
            CHECK(nvg_runtime_identity(rt, &id) == NVG_OK, "identity: %s", nvg_runtime_error(rt));
            CHECK(id.pci_vendor == 0x10de, "pci vendor %#x", id.pci_vendor);
            CHECK(strlen(id.manifest_sha256) == 64, "manifest hash '%s'", id.manifest_sha256);
            CHECK(id.driver_version[0] != 0, "no driver version");
            nvg_caps caps; memset(&caps, 0, sizeof caps); caps.h = (nvg_header){ NVG_STRUCT_CAPS, sizeof caps };
            CHECK(nvg_runtime_caps(rt, &caps) == NVG_OK, "caps");
            CHECK(caps.vk_api_version >= ((1u << 22) | (3u << 12)), "Vulkan %#x < 1.3", caps.vk_api_version);
            const char *need[] = { "VK_EXT_descriptor_heap", "VK_EXT_mesh_shader", "VK_KHR_timeline_semaphore",
                                   "VK_KHR_external_memory_fd" };
            for (size_t k = 0; k < sizeof need / sizeof *need; k++) {
                int found = 0;
                for (uint32_t e = 0; e < caps.device_extension_count; e++) found |= !strcmp(caps.device_extensions[e], need[k]);
                CHECK(found, "driver does not list %s", need[k]);
            }
            nvg_vk_entry vk; memset(&vk, 0, sizeof vk); vk.h = (nvg_header){ NVG_STRUCT_VK_ENTRY, sizeof vk };
            CHECK(nvg_runtime_vk(rt, &vk) == NVG_OK && vk.get_instance_proc_addr && vk.icd_interface_version >= 5, "vk entry");
            printf("NGI_REAL driver=%s pci=%04x:%04x extensions=%u vk=%u.%u\n", id.driver_version, id.pci_vendor,
                   id.pci_device, caps.device_extension_count, caps.vk_api_version >> 22, (caps.vk_api_version >> 12) & 0x3ff);
            nvg_runtime_close(rt);
        }
    }
    printf("NGI_TEST %s checks=%d failures=%d%s\n", failures ? "FAIL" : "PASS", checks, failures,
           real && *real ? "" : " (refusal paths only; set NVG_RUNTIME_LIB on the Mac for the driver checks)");
    return failures ? 1 : 0;
}
