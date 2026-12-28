/* SPDX-License-Identifier: GPL-3.0-only
 * Host test of the generated dispatch thunks (fixture headers, a fake Mesa): context dropped, arguments and returns
 * forwarded, a member no resolved name reaches left untouched, the first name that resolves wins. */
#include "gliDispatch.h"
#include "nvggl_dispatch.inc"
#include <stdio.h>
#include <string.h>

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

static GLenum seen_op; static GLfloat seen_val, rgba[4]; static const GLfloat *seen_v; static GLenum seen_t; static GLint seen_a; static int texaext;
static void m_accum(GLenum op, GLfloat v) { seen_op = op; seen_val = v; }
static void m_clear(GLfloat r, GLfloat g, GLfloat b, GLfloat a) { rgba[0] = r; rgba[1] = g; rgba[2] = b; rgba[3] = a; }
static GLenum m_err(void) { return 0x502; }
static void m_v3(const GLfloat *v) { seen_v = v; }
static GLboolean m_istex(GLuint t) { return t == 7; }
static const GLubyte *m_str(GLenum n) { return n == 1 ? (const GLubyte *)"NVGGL test" : NULL; }
static void m_texaext(GLenum t, GLint a) { texaext++; seen_t = t; seen_a = a; }

static GLuint seen_vao; static void m_bindvao(GLuint a) { seen_vao = a; }
static nvggl_proc resolve(const char *n) {
    if (!strcmp(n, "glAccum")) return (nvggl_proc)m_accum;
    if (!strcmp(n, "glClearColor")) return (nvggl_proc)m_clear;
    if (!strcmp(n, "glGetError")) return (nvggl_proc)m_err;
    if (!strcmp(n, "glVertex3fv")) return (nvggl_proc)m_v3;
    if (!strcmp(n, "glIsTexture")) return (nvggl_proc)m_istex;
    if (!strcmp(n, "glGetString")) return (nvggl_proc)m_str;
    if (!strcmp(n, "glTexAEXT")) return (nvggl_proc)m_texaext;   /* glTexA does not resolve: the second name serves */
    if (!strcmp(n, "glBindVertexArray")) return (nvggl_proc)m_bindvao;
    return NULL;                                                  /* glMultiA does not resolve at all */
}

int main(void) {
    GLIFunctionDispatch d; memset(&d, 0, sizeof d);
    unsigned char served[NVGGL_MEMBERS];
    GLIContext ctx = (GLIContext)0x1;
    int n = nvggl_fill_dispatch(&d, resolve, served);
    CHECK(n == 8 && NVGGL_MEMBERS == 16);
    d.accum(ctx, 5, 2.5f); CHECK(seen_op == 5 && seen_val == 2.5f);
    d.clear_color(ctx, .1f, .2f, .3f, .4f); CHECK(rgba[0] == .1f && rgba[3] == .4f);
    CHECK(d.get_error(ctx) == 0x502);
    GLfloat v[3]; d.vertex3fv(ctx, v); CHECK(seen_v == v);
    CHECK(d.is_texture(ctx, 7) == 1 && d.is_texture(ctx, 8) == 0);
    CHECK(!strcmp((const char *)d.get_string(ctx, 1), "NVGGL test"));
    d.tex_a(ctx, 3, 4); CHECK(texaext == 1 && seen_t == 3 && seen_a == 4);
    d.bind_vertex_array(ctx, 9); CHECK(seen_vao == 9);   /* a member named only by a gl3.h prototype */
    CHECK(d.twin == NULL && !served[15]);               /* ambiguous: not guessed */
    CHECK(d.multi_a == NULL && !served[4]);        /* nothing resolved: not ours, not invented */
    CHECK(d.apple_only == NULL && !served[7]);     /* no GL name reaches it */
    CHECK(served[0] && served[8]);
    printf(fails ? "gld dispatch: %d FAILED\n" : "gld dispatch: PASS\n", fails);
    return fails != 0;
}
