/* SPDX-License-Identifier: GPL-3.0-only */
/* Host test of nvg_ngx.c's loading and conventions against a double of the guest module (no GPU, no NGX). */
#include "nvg_ngx.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int checks, fails;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static int api = 3, missing;
static const char *dev_exts[] = { "VK_NVX_binary_import", "VK_NVX_image_view_handle", "VK_KHR_push_descriptor" };
static int f_api(void) { return api; }
static int f_req(unsigned *ni, const char ***ie, unsigned *nd, const char ***de) { *ni = 0; *ie = NULL; *nd = 3; *de = dev_exts; return 1; }
static int f_any(void) { return 1; }
static void *dl_open(const char *n) { return strcmp(n, "libnvg_ngx_probe.so") ? NULL : (void *)1; }
static void *dl_sym(void *h, const char *n)
{
    (void)h;
    if (missing && !strcmp(n, "nvg_ngx_probe_mfx_evaluate")) return NULL;
    if (!strcmp(n, "nvg_ngx_probe_api_version")) return (void *)f_api;
    if (!strcmp(n, "nvg_ngx_probe_required_extensions")) return (void *)f_req;
    return (void *)f_any;
}

int main(void)
{
    char why[256];
    CHECK(!nvg_ngx_load(NULL, NULL, why, sizeof why) && strstr(why, "guest dlopen"), "no guest dlopen: %s", why);
    struct nvg_ngx *n = nvg_ngx_load(dl_open, dl_sym, why, sizeof why);
    CHECK(n != NULL, "load: %s", why);
    const char *const *e = NULL; uint32_t ne = 0;
    CHECK(n && nvg_ngx_device_extensions(n, &e, &ne) == 0 && ne == 3 && !strcmp(e[0], "VK_NVX_binary_import"), "NGX's device extensions");
    struct nvg_ngx_answers a;
    CHECK(nvg_ngx_caps(n, 1920, 1080, &a) == -1, "no caps before start");
    nvg_ngx_free(n);
    api = 2;
    CHECK(!nvg_ngx_load(dl_open, dl_sym, why, sizeof why) && strstr(why, "v3"), "API v2 refused: %s", why);
    api = 3; missing = 1;
    CHECK(!nvg_ngx_load(dl_open, dl_sym, why, sizeof why) && strstr(why, "mfx_evaluate"), "missing entry refused: %s", why);
    missing = 0;
    memset(&a, 0, sizeof a);
    unsetenv("NVGMETAL_MFX_PROBE_JITTER");
    nvg_ngx_conventions(&a, 1);
    /* the card round of 18-dic: SR/DLAA on with jitter +1 (H1, H2); reactive mask passed (H3, 22-dic); RR (H4) not yet */
    CHECK(a.conventions_validated && a.jitter_sign == 1 && a.mask_validated && !a.rr_validated, "measured conventions without a hypothesis");
    setenv("NVGMETAL_MFX_PROBE_JITTER", "-1", 1);
    nvg_ngx_conventions(&a, 0);
    CHECK(a.jitter_sign == 1 && !a.rr_validated, "the hypothesis is for the probe only");
    nvg_ngx_conventions(&a, 1);
    CHECK(a.conventions_validated && a.jitter_sign == -1 && a.mask_validated && a.rr_validated, "the probe measures jitter -1");
    printf("nvg_ngx: %d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
