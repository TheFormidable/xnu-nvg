// SPDX-License-Identifier: GPL-3.0-only
// tools/tanda/gl_legacy.c: Chess's kind of GL without a window. A legacy (2.1) CGL context, offscreen, made current from
// this executable (outside the shared cache, so NVGGL gives it NVIDIA's compatibility profile), draws with fixed
// function into an FBO, with the app-side pixel store an old app leaves behind, and reads the result back.
// Prints "GL_LEGACY renderer=... version=..." and "GL_LEGACY PASS|FAIL ...".
#define GL_SILENCE_DEPRECATION
#include <OpenGL/OpenGL.h>
#include <OpenGL/gl.h>
#include <OpenGL/glext.h>
#include <stdio.h>
#include <string.h>
int main(void)
{
    CGLPixelFormatAttribute at[] = { kCGLPFAAccelerated, kCGLPFANoRecovery, kCGLPFAColorSize, 24, kCGLPFAAlphaSize, 8,
                                     kCGLPFADepthSize, 24, 0 };
    CGLPixelFormatObj pf = NULL;
    GLint n = 0;
    CGLContextObj ctx = NULL;
    if (CGLChoosePixelFormat(at, &pf, &n) || !pf || CGLCreateContext(pf, NULL, &ctx) || CGLSetCurrentContext(ctx)) {
        printf("GL_LEGACY FAIL no accelerated legacy context\n");
        return 1;
    }
    const char *ren = (const char *) glGetString(GL_RENDERER), *ver = (const char *) glGetString(GL_VERSION);
    printf("GL_LEGACY renderer=\"%s\" version=\"%s\"\n", ren ? ren : "", ver ? ver : "");
    const int W = 1081, H = 828;   /* Chess's window */
    GLuint fb, rb[2];
    glGenFramebuffersEXT(1, &fb);
    glGenRenderbuffersEXT(2, rb);
    glBindRenderbufferEXT(GL_RENDERBUFFER_EXT, rb[0]);
    glRenderbufferStorageEXT(GL_RENDERBUFFER_EXT, GL_RGBA8, W, H);
    glBindRenderbufferEXT(GL_RENDERBUFFER_EXT, rb[1]);
    glRenderbufferStorageEXT(GL_RENDERBUFFER_EXT, GL_DEPTH_COMPONENT24, W, H);
    glBindFramebufferEXT(GL_FRAMEBUFFER_EXT, fb);
    glFramebufferRenderbufferEXT(GL_FRAMEBUFFER_EXT, GL_COLOR_ATTACHMENT0_EXT, GL_RENDERBUFFER_EXT, rb[0]);
    glFramebufferRenderbufferEXT(GL_FRAMEBUFFER_EXT, GL_DEPTH_ATTACHMENT_EXT, GL_RENDERBUFFER_EXT, rb[1]);
    GLenum st = glCheckFramebufferStatusEXT(GL_FRAMEBUFFER_EXT);
    glViewport(0, 0, W, H);
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glOrtho(-1, 1, -1, 1, -1, 1);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
    glClearColor(0.0f, 0.2f, 0.8f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glEnable(GL_DEPTH_TEST);
    glColor3f(1.0f, 0.5f, 0.0f);
    glBegin(GL_TRIANGLES);
    glVertex2f(-0.8f, -0.8f); glVertex2f(0.8f, -0.8f); glVertex2f(0.0f, 0.8f);
    glEnd();
    /* what an old app leaves set: pack alignment 1 and row length / skip of its own last readback */
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glPixelStorei(GL_PACK_ROW_LENGTH, 0);
    unsigned char c[4] = { 0 }, k[4] = { 0 };
    glReadPixels(W / 2, H / 2, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, c);
    glReadPixels(2, H - 3, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, k);
    glFinish();
    GLenum e = glGetError();
    const int tri = c[0] == 255 && c[1] >= 126 && c[1] <= 129 && c[2] == 0, bg = k[0] == 0 && k[1] >= 50 && k[1] <= 52 && k[2] >= 203 && k[2] <= 205;
    const int nv = ren && strstr(ren, "NVIDIA") && ver && strstr(ver, "NVIDIA");
    printf("GL_LEGACY fbo 0x%x centre %u,%u,%u corner %u,%u,%u glerror 0x%x\n", st, c[0], c[1], c[2], k[0], k[1], k[2], e);
    printf("GL_LEGACY %s%s\n", tri && bg && !e && st == GL_FRAMEBUFFER_COMPLETE_EXT ? "PASS" : "FAIL",
           nv ? "" : " (not NVIDIA's GL)");
    CGLSetCurrentContext(NULL);
    CGLDestroyContext(ctx);
    return tri && bg && !e && nv ? 0 : 1;
}
