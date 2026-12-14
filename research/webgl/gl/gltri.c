// Minimal CGL OpenGL draw (legacy 2.1 profile and 3.2 core), to exercise GLEngine -> AppleMetalOpenGLRenderer -> Metal.
#define GL_SILENCE_DEPRECATION
#include <OpenGL/OpenGL.h>
#include <OpenGL/gl3.h>
#include <stdio.h>
#include <string.h>

static int run(int core)
{
    CGLPixelFormatAttribute a[] = { kCGLPFAAccelerated, kCGLPFAAllowOfflineRenderers,
        kCGLPFAOpenGLProfile, (CGLPixelFormatAttribute)(core ? kCGLOGLPVersion_3_2_Core : kCGLOGLPVersion_Legacy),
        kCGLPFAColorSize, 24, kCGLPFADepthSize, 24, 0 };
    CGLPixelFormatObj pf; GLint n = 0;
    CGLError e = CGLChoosePixelFormat(a, &pf, &n);
    printf("[%s] choose pf: %d (n=%d)\n", core ? "core" : "legacy", e, n);
    if (e || !pf) return 1;
    CGLContextObj ctx; e = CGLCreateContext(pf, NULL, &ctx);
    printf("create ctx: %d\n", e); if (e) return 1;
    CGLSetCurrentContext(ctx);
    printf("renderer: %s | %s | %s\n", glGetString(GL_RENDERER), glGetString(GL_VENDOR), glGetString(GL_VERSION));
    GLuint fbo, rb, db; glGenFramebuffers(1, &fbo); glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glGenRenderbuffers(1, &rb); glBindRenderbuffer(GL_RENDERBUFFER, rb); glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, 64, 64);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, rb);
    glGenRenderbuffers(1, &db); glBindRenderbuffer(GL_RENDERBUFFER, db); glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, 64, 64);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, db);
    printf("fbo status: %#x\n", glCheckFramebufferStatus(GL_FRAMEBUFFER));
    glViewport(0, 0, 64, 64); glClearColor(0, 0, 1, 1); glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    const char *vs = core ? "#version 150\nin vec2 p; void main(){gl_Position=vec4(p,0,1);}" : "#version 120\nattribute vec2 p; void main(){gl_Position=vec4(p,0,1);}";
    const char *fs = core ? "#version 150\nout vec4 o; uniform vec4 c; void main(){o=c;}" : "#version 120\nuniform vec4 c; void main(){gl_FragColor=c;}";
    GLuint v = glCreateShader(GL_VERTEX_SHADER), f = glCreateShader(GL_FRAGMENT_SHADER), pr = glCreateProgram();
    glShaderSource(v, 1, &vs, 0); glCompileShader(v); glShaderSource(f, 1, &fs, 0); glCompileShader(f);
    glAttachShader(pr, v); glAttachShader(pr, f); glBindAttribLocation(pr, 0, "p"); glLinkProgram(pr);
    GLint ok; glGetProgramiv(pr, GL_LINK_STATUS, &ok); printf("link: %d\n", ok);
    glUseProgram(pr); glUniform4f(glGetUniformLocation(pr, "c"), 1, 0, 0, 1);
    float tri[] = { -1, -1, 3, -1, -1, 3 };
    GLuint vao = 0, vbo; if (core) { glGenVertexArrays(1, &vao); glBindVertexArray(vao); }
    glGenBuffers(1, &vbo); glBindBuffer(GL_ARRAY_BUFFER, vbo); glBufferData(GL_ARRAY_BUFFER, sizeof tri, tri, GL_STATIC_DRAW);
    glEnableVertexAttribArray(0); glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, 0);
    printf("draw...\n"); fflush(stdout);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    unsigned char px[4] = {0}; glReadPixels(32, 32, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px);
    printf("pixel: %u %u %u %u  glError %#x\n", px[0], px[1], px[2], px[3], glGetError());
    CGLSetCurrentContext(NULL); CGLDestroyContext(ctx); CGLDestroyPixelFormat(pf);
    return 0;
}
int main(int c, char **v) { int r = run(0); r |= run(1); return r; }
