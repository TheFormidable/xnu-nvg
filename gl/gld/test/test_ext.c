/* SPDX-License-Identifier: GPL-3.0-only */
#define _POSIX_C_SOURCE 200809L
/* Host test of nvggl_ext.h: NVIDIA 620.70.06's GL 4.1 core list against the 24H241 dispatch table (members_24h241.inc,
 * written by run.sh from gl/macos-24H241/dispatch-map.json), every named slot served as on the Mac. What WebRender keys
 * on and has no slot must go; what has its slots or adds none must stay; the order is NVIDIA's. Then a table where
 * one slot is not served, and the unknown/empty cases. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "nvggl_ext_cmds.inc"
#include "nvggl_ext.h"
#include "members_24h241.inc"

/* OpenGL.framework 24H241's gl* exports (gl/macos-24H241/OpenGL.exports.txt, one per line) */
static char **g_exp;
static int g_nexp;
static int exp_cmp(const void *a, const void *b) { return strcmp(*(char *const *) a, *(char *const *) b); }
static int exported(const char *name, size_t len)
{
    char k[128];
    if (len >= sizeof k)
        return 0;
    memcpy(k, name, len), k[len] = 0;
    const char *kp = k;
    return bsearch(&kp, g_exp, (size_t) g_nexp, sizeof *g_exp, exp_cmp) != NULL;
}

static int has(const struct nvggl_ext_list *L, const char *e)
{
    for (int i = 0; i < L->n; i++)
        if (!strcmp(L->v[i], e))
            return 1;
    return 0;
}
int main(int argc, char **argv)
{
    assert(argc == 3);
    FILE *x = fopen(argv[2], "r");
    assert(x);
    char line[128];
    g_exp = calloc(8192, sizeof *g_exp);
    while (g_nexp < 8192 && fscanf(x, "%127s", line) == 1)
        g_exp[g_nexp++] = strdup(line);
    fclose(x);
    qsort(g_exp, (size_t) g_nexp, sizeof *g_exp, exp_cmp);
    printf("OpenGL.framework exports %d gl* entry points\n", g_nexp);
    FILE *f = fopen(argv[1], "r");
    assert(f);
    static char names[512][96];
    const char *in[512];
    int n = 0;
    while (n < 512 && fscanf(f, "%95s", names[n]) == 1)
        in[n] = names[n], n++;
    fclose(f);
    assert(n == 398);
    unsigned char served[NVGGL_MEMBERS_24H241];
    for (int i = 0; i < NVGGL_MEMBERS_24H241; i++)
        served[i] = members_24h241[i][0] != 0;
    struct nvggl_ext_list L;
    assert(!nvggl_ext_build(&L, in, n, members_24h241, NVGGL_MEMBERS_24H241, served, exported));
    printf("kept %d of %d, dropped %d for an entry point, %d unknown to gl.xml; first dropped: %s\n", L.n, n, L.dropped,
           L.unknown, L.why);
    /* Apple's names of vendor extensions follow the vendor's list (nvggl_ext_alias): AppKit's NSIOAccelSurface asserts
     * without GL_EXT_texture_rectangle (reinicio14, Chess) */
    assert(has(&L, "GL_ARB_texture_rectangle") && has(&L, "GL_EXT_texture_rectangle"));
    assert(!strcmp(L.v[L.n - 1], "GL_EXT_texture_rectangle"));
    const int aliases = 1;
    assert(L.n - aliases + L.dropped + L.unknown == n);
    /* WebRender's Device::new keys on these, and macOS has no slot for their entry points */
    const char *gone[] = { "GL_ARB_buffer_storage", "GL_ARB_copy_image", "GL_KHR_debug",
                           "GL_KHR_blend_equation_advanced", "GL_ARB_shader_storage_buffer_object",
                           "GL_ARB_invalidate_subdata", "GL_ARB_direct_state_access", "GL_KTX_buffer_region" };
    for (size_t i = 0; i < sizeof gone / sizeof *gone; i++)
        if (has(&L, gone[i]))
            printf("FAIL kept %s\n", gone[i]), exit(1);
    /* slots Apple's 4.1 table has, or nothing to call */
    const char *stay[] = { "GL_ARB_vertex_array_object", "GL_ARB_framebuffer_object", "GL_ARB_blend_func_extended",
                           "GL_ARB_sync", "GL_ARB_timer_query", "GL_EXT_texture_sRGB", "GL_ARB_texture_rg",
                           "GL_ARB_ES3_compatibility", "GL_EXT_texture_compression_s3tc", "GL_ARB_texture_swizzle", "GL_ARB_texture_storage", "GL_ARB_get_program_binary",
                           "GL_ARB_sampler_objects", "GL_EXT_framebuffer_object" };
    for (size_t i = 0; i < sizeof stay / sizeof *stay; i++)
        if (!has(&L, stay[i]))
            printf("FAIL dropped %s\n", stay[i]), exit(1);
    for (int i = 1; i < L.n - aliases; i++) {   /* NVIDIA's order kept */
        int a = -1, b = -1;
        for (int k = 0; k < n; k++)
            a = strcmp(in[k], L.v[i - 1]) ? a : k, b = strcmp(in[k], L.v[i]) ? b : k;
        assert(a < b);
    }
    size_t len = 0;   /* the string is the list, one space between */
    for (int i = 0; i < L.n; i++)
        len += strlen(L.v[i]) + (i > 0);
    assert(strlen(L.all) == len && !strncmp(L.all, L.v[0], strlen(L.v[0])));
    nvggl_ext_free(&L);

    /* glBindSampler's slot not the vendor's: the extension goes, and says why */
    for (int i = 0; i < NVGGL_MEMBERS_24H241; i++)
        if (!strcmp(members_24h241[i], "glBindSampler"))
            served[i] = 0;
    const char *one[] = { "GL_ARB_sampler_objects", "GL_EXT_texture_sRGB", "GL_NOT_IN_GL_XML" };
    assert(!nvggl_ext_build(&L, one, 3, members_24h241, NVGGL_MEMBERS_24H241, served, exported));
    assert(L.n == 1 && !strcmp(L.v[0], "GL_EXT_texture_sRGB") && !strcmp(L.all, "GL_EXT_texture_sRGB") && L.dropped == 1 &&
           L.unknown == 1 && strstr(L.why, "GL_ARB_sampler_objects (glBindSampler)"));
    nvggl_ext_free(&L);
    assert(!nvggl_ext_build(&L, one, 0, members_24h241, NVGGL_MEMBERS_24H241, served, NULL) && L.n == 0 && !strcmp(L.all, ""));
    nvggl_ext_free(&L);
    /* the alias only with the vendor's extension, and never twice */
    const char *rect[] = { "GL_EXT_texture_sRGB", "GL_ARB_texture_rectangle" };
    assert(!nvggl_ext_build(&L, rect, 2, members_24h241, NVGGL_MEMBERS_24H241, served, exported));
    assert(L.n == 3 && !strcmp(L.all, "GL_EXT_texture_sRGB GL_ARB_texture_rectangle GL_EXT_texture_rectangle"));
    nvggl_ext_free(&L);
    assert(!nvggl_ext_build(&L, rect, 1, members_24h241, NVGGL_MEMBERS_24H241, served, exported) && L.n == 1);
    nvggl_ext_free(&L);
    puts("gld ext filter: PASS");
    return 0;
}
