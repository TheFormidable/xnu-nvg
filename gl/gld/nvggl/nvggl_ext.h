/* SPDX-License-Identifier: GPL-3.0-only */
/* NVGGL: the extensions an app on macOS can really use from the GL vendor's list.
 *
 * An app gets GL entry points only from OpenGL.framework's exports, which call the CGL context's dispatch table. NVIDIA's
 * GL lists every extension it has, but an extension whose entry point has no slot there, or a slot NVIDIA does not serve,
 * cannot be used: the app loads NULL (WebRender: "gl function was not loaded", Firefox's GPU process dies). So an extension
 * is listed only when OpenGL.framework exports every entry point it adds (nvggl_ext_cmds.inc, from Khronos' gl.xml) and
 * the slot with that GL name, if the table names one, is NVIDIA's (a slot can exist with no export: the app's dlsym counts);
 * one gl.xml does not know is left out, as nothing says what it adds. The kept ones stay in the vendor's order.
 * Apple's own names for an extension the vendor lists under another name, with the same enums and no entry point of their
 * own, follow the vendor's list (nvggl_ext_alias): Apple's GL lists them and macOS code checks them by that name (AppKit's
 * NSIOAccelSurface asserts "Cannot copy surface data" without GL_EXT_texture_rectangle; old Mac apps check it too).
 * Needs nvggl_ext_cmds.inc included before it. Plain C: the host test builds it on Linux. */
#ifndef NVGGL_EXT_H
#define NVGGL_EXT_H
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct nvggl_name { const char *name; size_t len; int member; };
struct nvggl_ext_list {
    char *all;                  /* the kept names separated by one space (glGetString(GL_EXTENSIONS)) */
    const char **v;             /* each kept name, NUL-terminated, inside buf (glGetStringi) */
    char *buf;
    int n, dropped, unknown;    /* kept; left out for an entry point; left out as gl.xml does not know them */
    char why[512];              /* the first ones left out, with the entry point that is missing */
};

static int nvggl_name_cmp(const void *a, const void *b)
{
    const struct nvggl_name *x = a, *y = b;
    size_t n = x->len < y->len ? x->len : y->len;
    int r = memcmp(x->name, y->name, n);
    return r ? r : (x->len > y->len) - (x->len < y->len);
}
static int nvggl_ext_cmp(const void *k, const void *e)
{
    return strcmp((const char *) k, ((const char *const *) e)[0]);
}
/* the entry points gl.xml gives the extension, separated by one space ("" for none); NULL when it does not know it */
static const char *nvggl_ext_entry_points(const char *ext)
{
    const char *const *e = bsearch(ext, nvggl_ext_cmds, NVGGL_EXT_CMDS, sizeof *nvggl_ext_cmds, nvggl_ext_cmp);
    return e ? e[1] : NULL;
}

/* members: each member's GL names separated by one space (nvggl_member_gl); served[i] nonzero: member i is the vendor's.
 * exported(name, len): nonzero when an app can get that entry point (OpenGL.framework's dlsym); NULL: every one.
 * in: the vendor's n extension names. Returns 0, or -1 when memory runs out (L left empty). */
typedef int (*nvggl_exported_fn)(const char *name, size_t len);
/* { Apple's name, the vendor's name with the same enums }: GL_EXT_texture_rectangle is GL_ARB_texture_rectangle (both
 * TEXTURE_RECTANGLE 0x84F5 and its bindings, no entry points), the name Apple's GL lists */
static const char *const nvggl_ext_alias[][2] = { { "GL_EXT_texture_rectangle", "GL_ARB_texture_rectangle" } };
static int nvggl_ext_kept(const struct nvggl_ext_list *L, const char *name)
{
    for (int i = 0; i < L->n; i++)
        if (!strcmp(L->v[i], name))
            return 1;
    return 0;
}
static int nvggl_ext_build(struct nvggl_ext_list *L, const char *const *in, int n, const char *const *members,
                           int nmembers, const unsigned char *served, nvggl_exported_fn exported)
{
    memset(L, 0, sizeof *L);
    size_t nn = 0, total = 1;
    for (int i = 0; i < nmembers; i++)
        for (const char *p = members[i]; *p; p++)
            nn += p == members[i] || p[-1] == ' ';
    struct nvggl_name *ix = calloc(nn ? nn : 1, sizeof *ix);
    const int na = (int) (sizeof nvggl_ext_alias / sizeof nvggl_ext_alias[0]);
    for (int i = 0; i < n; i++)
        total += strlen(in[i]) + 1;
    for (int i = 0; i < na; i++)
        total += strlen(nvggl_ext_alias[i][0]) + 1;
    L->all = malloc(total);
    L->buf = malloc(total);
    L->v = calloc((size_t) (n + na > 0 ? n + na : 1), sizeof *L->v);
    if (!ix || !L->all || !L->buf || !L->v) {
        free(ix), free(L->all), free(L->buf), free(L->v);
        memset(L, 0, sizeof *L);
        return -1;
    }
    size_t k = 0;
    for (int i = 0; i < nmembers; i++)
        for (const char *p = members[i]; *p;) {
            const char *e = strchr(p, ' ');
            size_t len = e ? (size_t) (e - p) : strlen(p);
            ix[k++] = (struct nvggl_name){ p, len, i };
            p += len + (e != NULL);
        }
    qsort(ix, nn, sizeof *ix, nvggl_name_cmp);
    char *a = L->all, *b = L->buf;
    size_t w = 0;
    *a = 0;
    for (int i = 0; i < n; i++) {
        const char *cmds = nvggl_ext_entry_points(in[i]), *miss = NULL;
        size_t mlen = 0;
        if (!cmds) {
            L->unknown++;
            continue;
        }
        for (const char *p = cmds; *p && !miss;) {
            const char *e = strchr(p, ' ');
            size_t len = e ? (size_t) (e - p) : strlen(p);
            struct nvggl_name key = { p, len, 0 }, *hit = bsearch(&key, ix, nn, sizeof *ix, nvggl_name_cmp);
            /* exported, and when a member carries the name, one such member served: a name no member carries (glBindVertexArray
             * on 24H241: the table's ARB twins are unnamed) reaches whatever slot the export calls, which the takeover
             * covers apart from these tables (APPLE adapters) */
            int ok = !exported || exported(p, len);
            if (ok && hit) {
                ok = 0;
                struct nvggl_name *lo = hit, *hi = hit;
                while (lo > ix && !nvggl_name_cmp(lo - 1, &key))
                    lo--;
                while (hi + 1 < ix + nn && !nvggl_name_cmp(hi + 1, &key))
                    hi++;
                for (struct nvggl_name *q = lo; q <= hi && !ok; q++)
                    ok = served[q->member] != 0;
            }
            if (!ok)
                miss = p, mlen = len;
            p += len + (e != NULL);
        }
        if (miss) {
            if (L->dropped++ < 12 && w < sizeof L->why - 2)
                w += (size_t) snprintf(L->why + w, sizeof L->why - w, "%s%s (%.*s)", w ? ", " : "", in[i], (int) mlen, miss);
            if (w >= sizeof L->why)
                w = sizeof L->why - 1;
            continue;
        }
        size_t len = strlen(in[i]);
        if (L->n)
            *a++ = ' ';
        memcpy(a, in[i], len);
        a += len;
        *a = 0;
        memcpy(b, in[i], len + 1);
        L->v[L->n++] = b;
        b += len + 1;
    }
    for (int i = 0; i < na; i++) {
        if (!nvggl_ext_kept(L, nvggl_ext_alias[i][1]) || nvggl_ext_kept(L, nvggl_ext_alias[i][0]))
            continue;
        size_t len = strlen(nvggl_ext_alias[i][0]);
        if (L->n)
            *a++ = ' ';
        memcpy(a, nvggl_ext_alias[i][0], len + 1);
        a += len;
        memcpy(b, nvggl_ext_alias[i][0], len + 1);
        L->v[L->n++] = b;
        b += len + 1;
    }
    free(ix);
    return 0;
}
static void nvggl_ext_free(struct nvggl_ext_list *L)
{
    free(L->all), free(L->buf), free(L->v);
    memset(L, 0, sizeof *L);
}
#endif
