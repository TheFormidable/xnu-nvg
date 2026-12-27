/* SPDX-License-Identifier: GPL-3.0-only
 * glbench: coste por dibujo de OpenGL en esta GPU (el GL propietario de NVIDIA que instala xnu-nvg, o el de Apple sobre
 * Metal si la app no lo toma), con la forma de un pase de bloques de un juego de vóxeles: por cuadro, N mallas pequeñas
 * indexadas con un uniform distinto antes de cada una, y glFinish. Da cuadros/s y microsegundos por dibujo, y lee un
 * píxel para comprobar que se dibujó.
 * uso: glbench [dibujos por cuadro] [cuadros]     (por defecto 4000 300) */
#define GL_SILENCE_DEPRECATION
#include <OpenGL/OpenGL.h>
#include <OpenGL/gl3.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

static double s_now(void) { return clock_gettime_nsec_np(CLOCK_UPTIME_RAW) / 1e9; }
static GLuint sh(GLenum k, const char *src)
{
    GLuint s = glCreateShader(k); glShaderSource(s, 1, &src, NULL); glCompileShader(s);
    GLint ok = 0; glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) { char l[512]; glGetShaderInfoLog(s, sizeof l, NULL, l); fprintf(stderr, "glbench: shader: %s\n", l); exit(2); }
    return s;
}
int main(int argc, char **argv)
{
    const int draws = argc > 1 ? atoi(argv[1]) : 4000, frames = argc > 2 ? atoi(argv[2]) : 300, W = 1280, H = 720;
    CGLPixelFormatAttribute at[] = { kCGLPFAOpenGLProfile, (CGLPixelFormatAttribute)kCGLOGLPVersion_GL4_Core, kCGLPFAAccelerated,
                                     kCGLPFAAllowOfflineRenderers, (CGLPixelFormatAttribute)0 };
    CGLPixelFormatObj pf; GLint npf; CGLContextObj ctx;
    if (CGLChoosePixelFormat(at, &pf, &npf) || !pf || CGLCreateContext(pf, NULL, &ctx)) { fprintf(stderr, "glbench: sin contexto GL 4.1\n"); return 2; }
    CGLSetCurrentContext(ctx);
    printf("GL: %s | %s | %s\n", glGetString(GL_VENDOR), glGetString(GL_RENDERER), glGetString(GL_VERSION));
    GLuint fbo, rb[2]; glGenFramebuffers(1, &fbo); glBindFramebuffer(GL_FRAMEBUFFER, fbo); glGenRenderbuffers(2, rb);
    glBindRenderbuffer(GL_RENDERBUFFER, rb[0]); glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, W, H);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, rb[0]);
    glBindRenderbuffer(GL_RENDERBUFFER, rb[1]); glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, W, H);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, rb[1]);
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) { fprintf(stderr, "glbench: FBO incompleto\n"); return 2; }
    GLuint p = glCreateProgram();
    glAttachShader(p, sh(GL_VERTEX_SHADER, "#version 410 core\nlayout(location=0) in vec3 a; uniform vec3 off; void main(){ gl_Position = vec4(a*0.02 + off, 1); }"));
    glAttachShader(p, sh(GL_FRAGMENT_SHADER, "#version 410 core\nout vec4 c; void main(){ c = vec4(0.25, 0.5, 0.75, 1); }"));
    glLinkProgram(p); glUseProgram(p);
    const GLint off = glGetUniformLocation(p, "off");
    /* a cube: 8 vertices, 36 indices */
    static const float v[] = { -1,-1,-1, 1,-1,-1, 1,1,-1, -1,1,-1, -1,-1,1, 1,-1,1, 1,1,1, -1,1,1 };
    static const unsigned short ix[] = { 0,1,2,0,2,3, 4,6,5,4,7,6, 0,4,5,0,5,1, 3,2,6,3,6,7, 0,3,7,0,7,4, 1,5,6,1,6,2 };
    GLuint vao, vb, ib; glGenVertexArrays(1, &vao); glBindVertexArray(vao);
    glGenBuffers(1, &vb); glBindBuffer(GL_ARRAY_BUFFER, vb); glBufferData(GL_ARRAY_BUFFER, sizeof v, v, GL_STATIC_DRAW);
    glGenBuffers(1, &ib); glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ib); glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof ix, ix, GL_STATIC_DRAW);
    glEnableVertexAttribArray(0); glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 0, 0);
    glViewport(0, 0, W, H); glEnable(GL_DEPTH_TEST);
    double t0 = 0;
    for (int f = 0; f < frames + 10; f++) {
        if (f == 10) { glFinish(); t0 = s_now(); }   /* 10 frames of warm-up */
        glClearColor(0, 0, 0, 1); glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        for (int i = 0; i < draws; i++) {
            glUniform3f(off, (float)(i % 80) / 40.0f - 0.99f, (float)(i / 80 % 50) / 25.0f - 0.98f, 0.5f);
            glDrawElements(GL_TRIANGLES, 36, GL_UNSIGNED_SHORT, 0);
        }
        glFinish();
    }
    const double t = s_now() - t0;
    unsigned char px[4] = { 0 };
    glReadPixels(W / 2 + 2, H / 2 + 2, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px);
    const int drawn = px[2] > 150 && px[1] > 100;
    printf("%d dibujos/cuadro, %d cuadros: %.1f cuadros/s, %.2f us por dibujo; píxel %u,%u,%u (%s), glGetError 0x%x\n",
           draws, frames, frames / t, t * 1e6 / ((double)frames * draws), px[0], px[1], px[2], drawn ? "dibujado" : "vacío", glGetError());
    printf("GLBENCH %s\n", drawn ? "PASS" : "FAIL");
    return !drawn;
}
