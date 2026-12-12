/* SPDX-License-Identifier: Apache-2.0
 * Host test of nvg_gl_loader.c against a double of the driver's global/instance entry points (no GPU, no Vulkan). */
#include "nvg_gl_loader.h"
#include <pthread.h>
#include <stdio.h>
#include <string.h>

static int fails;
#define CHECK(c, m) do { if (!(c)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, m); fails++; } } while (0)

static int provider_calls, provider_ok = 1, driver_has_version = 1, create_calls;
static void *g_inst = (void *)0x1234;

static int32_t fake_create(const void *ci, const void *alloc, void **inst) { (void)ci; (void)alloc; create_calls++; *inst = g_inst; return 0; }
static int32_t fake_enum(const char *layer, uint32_t *n, void *p) { CHECK(layer == NULL, "layer reaches the driver"); (void)p; *n = 3; return 0; }
static int32_t fake_version(uint32_t *v) { *v = (1u << 22) | (4u << 12); return 0; }
static int32_t fake_physdevs(void) { return 77; }
static void *fake_gdpa(void *dev, const char *name) { (void)name; return dev; }
static void *fake_gipa(uint64_t inst, const char *name) {
    if (!inst) {
        if (!strcmp(name, "vkCreateInstance")) return (void *)fake_create;
        if (!strcmp(name, "vkEnumerateInstanceExtensionProperties")) return (void *)fake_enum;
        if (!strcmp(name, "vkEnumerateInstanceVersion")) return driver_has_version ? (void *)fake_version : NULL;
        return NULL;
    }
    if (!strcmp(name, "vkGetDeviceProcAddr")) return (void *)fake_gdpa;
    return !strcmp(name, "vkEnumeratePhysicalDevices") ? (void *)fake_physdevs : NULL;
}
static int provider(nvg_gl_icd *out, char *why, size_t n) {
    __atomic_add_fetch(&provider_calls, 1, __ATOMIC_SEQ_CST);
    if (!provider_ok) { snprintf(why, n, "runtime refused: test"); return 1; }
    out->get_instance_proc_addr = fake_gipa;
    return 0;
}

typedef struct { int32_t t, p; const void *next; uint32_t f; int32_t p2; const void *app; uint32_t lc; int32_t p3;
                 const char *const *layers; uint32_t ec; int32_t p4; const char *const *exts; } ci_t;

static void *hammer(void *a) {
    (void)a;
    for (int i = 0; i < 2000; i++) if (vkGetInstanceProcAddr((void *)1, "vkEnumeratePhysicalDevices") != (void *)fake_physdevs) fails++;
    return NULL;
}

int main(void) {
    uint32_t v = 0, n = 99;
    /* no provider: nothing works, nothing falls back */
    nvg_gl_loader_set_provider(NULL);
    CHECK(vkEnumerateInstanceVersion(&v) == -3, "no provider -> init failed");
    CHECK(strstr(nvg_gl_loader_error(), "no NGI runtime provider"), "reason says so");
    CHECK(vkGetInstanceProcAddr((void *)1, "vkEnumeratePhysicalDevices") == NULL, "no instance functions without a runtime");
    CHECK(vkGetInstanceProcAddr(NULL, "vkCreateInstance") == (void *)vkCreateInstance, "global names are answered even so");

    /* provider refuses: sticky, reason kept, asked once */
    nvg_gl_loader_reset_for_test(); nvg_gl_loader_set_provider(provider); provider_ok = 0; provider_calls = 0;
    CHECK(vkEnumerateInstanceExtensionProperties(NULL, &n, NULL) == -3, "refused runtime -> init failed");
    CHECK(vkCreateInstance(&(ci_t){.t = 1}, NULL, (void *[]){0}) == -3, "create fails too");
    CHECK(provider_calls == 1 && !strcmp(nvg_gl_loader_error(), "runtime refused: test"), "asked once, reason kept");

    /* provider works */
    nvg_gl_loader_reset_for_test(); provider_ok = 1; provider_calls = 0;
    CHECK(vkEnumerateInstanceVersion(&v) == 0 && v == ((1u << 22) | (4u << 12)), "driver's instance version");
    CHECK(nvg_gl_loader_error()[0] == 0, "no error when ready");
    driver_has_version = 0; nvg_gl_loader_reset_for_test();
    CHECK(vkEnumerateInstanceVersion(&v) == 0 && v == 0x00400000u, "no vkEnumerateInstanceVersion in the driver -> 1.0");
    driver_has_version = 1;
    n = 0; CHECK(vkEnumerateInstanceExtensionProperties(NULL, &n, NULL) == 0 && n == 3, "extensions are the driver's");
    CHECK(vkEnumerateInstanceExtensionProperties("VK_LAYER_x", &n, NULL) == -6, "a layer name is not present");
    n = 9; CHECK(vkEnumerateInstanceLayerProperties(&n, NULL) == 0 && n == 0, "zero layers");

    const char *layers[] = {"VK_LAYER_KHRONOS_validation"};
    void *inst = NULL;
    ci_t ci = {.t = 1, .lc = 1, .layers = layers};
    CHECK(vkCreateInstance(&ci, NULL, &inst) == -6 && create_calls == 0, "layers refused before the driver sees them");
    ci.lc = 0;
    CHECK(vkGetDeviceProcAddr((void *)1, "vkCmdDraw") == NULL, "no device functions before an instance");
    CHECK(vkCreateInstance(&ci, NULL, &inst) == 0 && inst == g_inst && create_calls == 1, "create reaches the driver");
    CHECK(vkGetDeviceProcAddr((void *)1, "vkCmdDraw") == (void *)1, "device commands are the driver's");
    CHECK(vkGetDeviceProcAddr(NULL, "vkCmdDraw") == NULL, "null device");
    CHECK(vkCreateInstance(NULL, NULL, &inst) == -3, "null create info");

    CHECK(vkGetInstanceProcAddr(NULL, "vkGetInstanceProcAddr") == (void *)vkGetInstanceProcAddr, "gipa of gipa");
    CHECK(vkGetInstanceProcAddr(NULL, "vkEnumeratePhysicalDevices") == NULL, "instance command without instance");
    CHECK(vkGetInstanceProcAddr(NULL, NULL) == NULL && vkGetInstanceProcAddr(g_inst, NULL) == NULL, "null name");
    CHECK(vkGetInstanceProcAddr(g_inst, "vkEnumeratePhysicalDevices") == (void *)fake_physdevs, "instance commands are the driver's, unwrapped");
    CHECK(vkGetInstanceProcAddr(g_inst, "vkNoSuchThing") == NULL, "unknown stays NULL (never a stub)");

    /* one runtime open however many threads race */
    nvg_gl_loader_reset_for_test(); provider_calls = 0;
    pthread_t th[8];
    for (int i = 0; i < 8; i++) pthread_create(&th[i], NULL, hammer, NULL);
    for (int i = 0; i < 8; i++) pthread_join(th[i], NULL);
    CHECK(provider_calls == 1, "provider called once under contention");

    printf(fails ? "nvg_gl_loader: %d FAILED\n" : "nvg_gl_loader: PASS\n", fails);
    return fails != 0;
}
