/* SPDX-License-Identifier: GPL-3.0-only
 *
 * libnvg_vkredirect.dylib: the proprietary NVIDIA Vulkan driver for apps that carry their own MoltenVK (auditoría G5b).
 *
 * G5 (libnvg_vkapps + the loader manifest) serves apps that open the Khronos loader. Many apps never do: LWJGL (Minecraft),
 * SDL builds and game ports dlopen the libMoltenVK.dylib or MoltenVK.framework they ship, so Vulkan runs over Metal and
 * the NVIDIA driver is never asked. This library is inserted into every app of the session (tools/vulkan-apps.sh writes
 * a LaunchAgent that sets DYLD_INSERT_LIBRARIES; SIP binaries and hardened apps without allow-dyld-environment-variables
 * ignore it) and interposes dlopen: when the path names MoltenVK, the app gets the Khronos loader installed beside this
 * library instead, with the loader told to use only the G5 manifest. Every other dlopen goes through untouched, so for an
 * app that never opens MoltenVK this library does nothing but one string compare per dlopen.
 *
 * Off when any piece is missing (loader, manifest or NVGMetal's facade: the app then keeps its MoltenVK), when the file
 * OFF beside this library exists (all apps), or for a process named in the file EXCLUDE beside it (one name per line,
 * a way out for an app that breaks, not a per-app fix). No fallback after the redirect: a failure is the driver's to fix.
 * Depends on libSystem only: it is mapped into every app of the session. */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <limits.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include "nvg_vkredirect.h"

/* MoltenVK as apps ship it: libMoltenVK.dylib (LWJGL, SDL, Vulkan SDK) or the framework binary (MoltenVK.framework/MoltenVK,
 * with or without Versions/A). The name alone, without a directory, counts too (dlopen searches for it). */
int nvg_vkredirect_is_moltenvk(const char *path)
{
    if (!path) return 0;
    const char *b = strrchr(path, '/');
    b = b ? b + 1 : path;
    if (!strcmp(b, "libMoltenVK.dylib")) return 1;
    if (strcmp(b, "MoltenVK")) return 0;
    if (b == path) return 0;                                       /* a bare "MoltenVK" is no framework */
    size_t n = (size_t)(b - path);                                 /* path[0..n) ends with '/' */
    static const char *const dirs[] = { "MoltenVK.framework/", "MoltenVK.framework/Versions/A/",
                                        "MoltenVK.framework/Versions/Current/" };
    for (size_t i = 0; i < sizeof dirs / sizeof *dirs; i++) {
        size_t d = strlen(dirs[i]);
        if (n >= d && !memcmp(path + n - d, dirs[i], d) && (n == d || path[n - d - 1] == '/')) return 1;
    }
    return 0;
}

/* EXCLUDE holds process names, one per line ('#' starts a comment). Returns 1 when name is listed. */
int nvg_vkredirect_excluded(const char *list, const char *name)
{
    if (!list || !name || !*name) return 0;
    size_t nl = strlen(name);
    for (const char *p = list; *p;) {
        const char *e = strchr(p, '\n');
        size_t len = e ? (size_t)(e - p) : strlen(p);
        while (len && (p[len - 1] == '\r' || p[len - 1] == ' ' || p[len - 1] == '\t')) len--;
        while (len && (*p == ' ' || *p == '\t')) p++, len--;
        if (len && *p != '#' && len == nl && !memcmp(p, name, nl)) return 1;
        if (!e) break;
        p = e + 1;
    }
    return 0;
}

int nvg_vkredirect_decide(const struct nvg_vkredirect_env *e, const char *path)
{
    if (!nvg_vkredirect_is_moltenvk(path)) return NVG_VKREDIRECT_PASS;
    if (e->off) return NVG_VKREDIRECT_OFF;
    if (e->excluded) return NVG_VKREDIRECT_EXCLUDED;
    if (!e->have_loader || !e->have_manifest || !e->have_facade) return NVG_VKREDIRECT_MISSING;
    return NVG_VKREDIRECT_LOADER;
}

#ifdef __APPLE__
#include <os/log.h>

#define FACADE "/Library/GPUBundles/NVGMetal.bundle/Contents/MacOS/libnvg_vulkan.dylib"
#define MANIFEST "/usr/local/share/vulkan/icd.d/xnu-nvg_icd.json"

static pthread_once_t g_once = PTHREAD_ONCE_INIT;
static struct nvg_vkredirect_env g_env;
static char g_loader[PATH_MAX];

static int exists(const char *p) { struct stat st; return p[0] && stat(p, &st) == 0; }
static void log_line(const char *what, const char *path)
{
    static os_log_t h;
    if (!h) h = os_log_create("com.theformidable.xnu-nvg.metal", "vkredirect");
    os_log(h, "NVG_VKREDIRECT %{public}s: %{public}s in %{public}s", what, path ? path : "(null)", getprogname());
}
static void setup(void)
{
    Dl_info di;
    char dir[PATH_MAX] = "", f[PATH_MAX];
    if (dladdr((const void *)setup, &di) && di.dli_fname) {
        const char *s = strrchr(di.dli_fname, '/');
        if (s && (size_t)(s - di.dli_fname) < sizeof dir) snprintf(dir, sizeof dir, "%.*s", (int)(s - di.dli_fname), di.dli_fname);
    }
    if (!dir[0]) return;                                            /* every have_* stays 0: no redirect */
    snprintf(g_loader, sizeof g_loader, "%s/libvulkan.1.dylib", dir);
    snprintf(f, sizeof f, "%s/OFF", dir);
    g_env.off = exists(f);
    snprintf(f, sizeof f, "%s/EXCLUDE", dir);
    FILE *x = fopen(f, "r");
    if (x) {
        char list[4096];
        size_t n = fread(list, 1, sizeof list - 1, x);
        list[n] = 0;
        fclose(x);
        g_env.excluded = nvg_vkredirect_excluded(list, getprogname());
    }
    g_env.have_loader = exists(g_loader);
    g_env.have_manifest = exists(MANIFEST);
    g_env.have_facade = exists(FACADE);
}

static void *nvg_dlopen(const char *path, int mode)
{
    if (!nvg_vkredirect_is_moltenvk(path)) return dlopen(path, mode);   /* the common case: nothing else is looked at */
    pthread_once(&g_once, setup);
    switch (nvg_vkredirect_decide(&g_env, path)) {
    case NVG_VKREDIRECT_LOADER: break;
    case NVG_VKREDIRECT_MISSING: log_line("missing loader, manifest or NVGMetal, keeping", path); return dlopen(path, mode);
    default: return dlopen(path, mode);
    }
    /* the loader reads these once, at its first vkCreateInstance / enumerate: only NVIDIA's driver, through G5 */
    if (!getenv("VK_DRIVER_FILES") && !getenv("VK_ICD_FILENAMES")) setenv("VK_DRIVER_FILES", MANIFEST, 0);
    void *h = dlopen(g_loader, mode);
    log_line(h ? "MoltenVK -> NVIDIA Vulkan" : "loader dlopen failed for", path);
    return h;
}

/* dyld interposing: every image of the process that binds dlopen gets nvg_dlopen; this image's own calls are not interposed */
__attribute__((used, section("__DATA,__interpose"))) static const struct { const void *with, *replace; } nvg_interpose_dlopen = {
    (const void *)(unsigned long)&nvg_dlopen, (const void *)(unsigned long)&dlopen };
#endif
