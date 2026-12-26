// SPDX-License-Identifier: GPL-3.0-only
// tools/tanda/gl_bench.c [FRAMES]: what the GL fallback path (G3: Apple's GL over NVGMetal) pays for, offscreen and
// without a window. A legacy CGL context draws FRAMES frames into an FBO; each frame makes 8 textures (256x256 RGBA,
// uploaded), draws 64 textured quads with them, deletes them (texture recycling), flushes (flush without a thread
// hop) and finishes (waitUntilComplete by event). Times glFlush and glFinish apart from the frame.
// Prints "GL_BENCH renderer=... version=...", "GL_BENCH frames=N frame_ms=... flush_us=... finish_us=... tex_us=..."
// and "GL_BENCH PASS|FAIL" (the last frame's pixel and glGetError). Run it with NVGGL_APPLE=1 for Apple's GL.
#define GL_SILENCE_DEPRECATION
#include <OpenGL/OpenGL.h>
#include <OpenGL/gl.h>
#include <OpenGL/glext.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
static double now_us(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1e6 + t.tv_nsec / 1e3;
}
static int cmp(const void *a, const void *b)
{
    double x = *(const double *) a, y = *(const double *) b;
    return x < y ? -1 : x > y;
}
static double median(double *v, int n)
{
    qsort(v, n, sizeof *v, cmp);
    return v[n / 2];
}
int main(int argc, char **argv)
{
    int frames = argc > 1 ? atoi(argv[1]) : 300;
    if (frames < 10)
        frames = 10;
    CGLPixelFormatAttribute at[] = { kCGLPFAAccelerated, kCGLPFANoRecovery, kCGLPFAColorSize, 24, kCGLPFAAlphaSize, 8, 0 };
    CGLPixelFormatObj pf = NULL;
    GLint n = 0;
    CGLContextObj ctx = NULL;
    if (CGLChoosePixelFormat(at, &pf, &n) || !pf || CGLCreateContext(pf, NULL, &ctx) || CGLSetCurrentContext(ctx)) {
        printf("GL_BENCH FAIL no accelerated context\n");
        return 1;
    }
    const char *ren = (const char *) glGetString(GL_RENDERER), *ver = (const char *) glGetString(GL_VERSION);
    printf("GL_BENCH renderer=\"%s\" version=\"%s\"\n", ren ? ren : "", ver ? ver : "");
    const int W = 1024, H = 768, T = 256, NT = 8, Q = 64;
    GLuint fb, rb;
    glGenFramebuffersEXT(1, &fb);
    glGenRenderbuffersEXT(1, &rb);
    glBindRenderbufferEXT(GL_RENDERBUFFER_EXT, rb);
    glRenderbufferStorageEXT(GL_RENDERBUFFER_EXT, GL_RGBA8, W, H);
    glBindFramebufferEXT(GL_FRAMEBUFFER_EXT, fb);
    glFramebufferRenderbufferEXT(GL_FRAMEBUFFER_EXT, GL_COLOR_ATTACHMENT0_EXT, GL_RENDERBUFFER_EXT, rb);
    if (glCheckFramebufferStatusEXT(GL_FRAMEBUFFER_EXT) != GL_FRAMEBUFFER_COMPLETE_EXT) {
        printf("GL_BENCH FAIL fbo incomplete\n");
        return 1;
    }
    glViewport(0, 0, W, H);
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glOrtho(0, 1, 0, 1, -1, 1);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
    glEnable(GL_TEXTURE_2D);
    unsigned char *px = malloc((size_t) T * T * 4);
    double *fr = malloc(sizeof(double) * frames), *fl = malloc(sizeof(double) * frames),
           *fi = malloc(sizeof(double) * frames), *tx = malloc(sizeof(double) * frames);
    double t_all = now_us();
    for (int f = 0; f < frames; f++) {
        double t0 = now_us();
        unsigned char g = (unsigned char)(f * 7);
        for (int i = 0; i < T * T; i++)
            px[i * 4] = 255, px[i * 4 + 1] = g, px[i * 4 + 2] = 0, px[i * 4 + 3] = 255;
        GLuint tex[NT];
        glGenTextures(NT, tex);
        for (int i = 0; i < NT; i++) {
            glBindTexture(GL_TEXTURE_2D, tex[i]);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, T, T, 0, GL_RGBA, GL_UNSIGNED_BYTE, px);
        }
        double t1 = now_us();
        glClearColor(0, 0, 1, 1);
        glClear(GL_COLOR_BUFFER_BIT);
        for (int q = 0; q < Q; q++) {
            glBindTexture(GL_TEXTURE_2D, tex[q % NT]);
            float x = (q % 8) / 8.0f, y = (q / 8) / 8.0f, s = 1 / 8.0f;
            glBegin(GL_QUADS);
            glTexCoord2f(0, 0); glVertex2f(x, y);
            glTexCoord2f(1, 0); glVertex2f(x + s, y);
            glTexCoord2f(1, 1); glVertex2f(x + s, y + s);
            glTexCoord2f(0, 1); glVertex2f(x, y + s);
            glEnd();
        }
        glDeleteTextures(NT, tex);
        double t2 = now_us();
        glFlush();
        double t3 = now_us();
        glFinish();
        double t4 = now_us();
        tx[f] = t1 - t0, fl[f] = t3 - t2, fi[f] = t4 - t3, fr[f] = t4 - t0;
    }
    t_all = now_us() - t_all;
    unsigned char c[4] = { 0 };
    glReadPixels(W / 2, H / 2, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, c);
    GLenum e = glGetError();
    unsigned char g = (unsigned char)((frames - 1) * 7);
    int ok = c[0] == 255 && c[1] == g && c[2] == 0 && !e;
    printf("GL_BENCH frames=%d total_ms=%.1f fps=%.1f frame_ms=%.3f flush_us=%.1f finish_us=%.1f tex_us=%.1f "
           "(medians)\n",
           frames, t_all / 1e3, frames / (t_all / 1e6), median(fr, frames) / 1e3, median(fl, frames),
           median(fi, frames), median(tx, frames));
    printf("GL_BENCH pixel %u,%u,%u want 255,%u,0 glerror 0x%x\n", c[0], c[1], c[2], g, e);
    printf("GL_BENCH %s\n", ok ? "PASS" : "FAIL");
    CGLSetCurrentContext(NULL);
    CGLDestroyContext(ctx);
    return ok ? 0 : 1;
}
