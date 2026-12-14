// Firefox-like WebGL backing: IOSurface color texture (CGLTexImageIOSurface2D, RECTANGLE), 4x MSAA RGBA8 + D24S8 renderbuffers, blit resolve.
#define GL_SILENCE_DEPRECATION
#include <OpenGL/OpenGL.h>
#include <OpenGL/CGLIOSurface.h>
#include <OpenGL/gl3.h>
#include <OpenGL/gl3ext.h>
#include <IOSurface/IOSurface.h>
#include <CoreFoundation/CoreFoundation.h>
#include <stdio.h>
#include <stdlib.h>
#ifndef GL_TEXTURE_RECTANGLE
#define GL_TEXTURE_RECTANGLE 0x84F5
#endif
static IOSurfaceRef mksurf(int w, int h) {
    int bpe = 4, bpr = w * 4, fmt = 'BGRA';
    CFMutableDictionaryRef d = CFDictionaryCreateMutable(0, 0, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    #define P(k, v) { CFNumberRef n = CFNumberCreate(0, kCFNumberIntType, &v); CFDictionarySetValue(d, k, n); CFRelease(n); }
    P(kIOSurfaceWidth, w) P(kIOSurfaceHeight, h) P(kIOSurfaceBytesPerElement, bpe) P(kIOSurfaceBytesPerRow, bpr) P(kIOSurfacePixelFormat, fmt)
    return IOSurfaceCreate(d);
}
int main(int argc, char **argv) {
    int samples = argc > 1 ? atoi(argv[1]) : 4;
    CGLPixelFormatAttribute a[] = { kCGLPFAAccelerated, kCGLPFAAllowOfflineRenderers, kCGLPFAOpenGLProfile, (CGLPixelFormatAttribute)kCGLOGLPVersion_3_2_Core, 0 };
    CGLPixelFormatObj pf; GLint n; CGLContextObj ctx;
    if (CGLChoosePixelFormat(a, &pf, &n) || CGLCreateContext(pf, 0, &ctx)) { puts("ctx fail"); return 1; }
    CGLSetCurrentContext(ctx);
    printf("renderer %s, samples %d\n", glGetString(GL_RENDERER), samples);
    const int W = 64, H = 64;
    IOSurfaceRef s = mksurf(W, H);
    GLuint tex; glGenTextures(1, &tex); glBindTexture(GL_TEXTURE_RECTANGLE, tex);
    CGLError e = CGLTexImageIOSurface2D(ctx, GL_TEXTURE_RECTANGLE, GL_RGBA, W, H, GL_BGRA, GL_UNSIGNED_INT_8_8_8_8_REV, s, 0);
    printf("CGLTexImageIOSurface2D %d\n", e);
    GLuint rfbo; glGenFramebuffers(1, &rfbo); glBindFramebuffer(GL_FRAMEBUFFER, rfbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_RECTANGLE, tex, 0);
    printf("resolve fbo %#x\n", glCheckFramebufferStatus(GL_FRAMEBUFFER));
    GLuint mfbo, crb, dsrb; glGenFramebuffers(1, &mfbo); glBindFramebuffer(GL_FRAMEBUFFER, mfbo);
    glGenRenderbuffers(1, &crb); glBindRenderbuffer(GL_RENDERBUFFER, crb); glRenderbufferStorageMultisample(GL_RENDERBUFFER, samples, GL_RGBA8, W, H);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, crb);
    glGenRenderbuffers(1, &dsrb); glBindRenderbuffer(GL_RENDERBUFFER, dsrb); glRenderbufferStorageMultisample(GL_RENDERBUFFER, samples, GL_DEPTH24_STENCIL8, W, H);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, dsrb);
    printf("msaa fbo %#x err %#x\n", glCheckFramebufferStatus(GL_FRAMEBUFFER), glGetError());
    glViewport(0, 0, W, H); glClearColor(0, 0, 1, 1); glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
    const char *vs = "#version 150\nin vec2 p; void main(){gl_Position=vec4(p,0,1);}", *fs = "#version 150\nout vec4 o; uniform vec4 c; void main(){o=c;}";
    GLuint v = glCreateShader(GL_VERTEX_SHADER), f = glCreateShader(GL_FRAGMENT_SHADER), pr = glCreateProgram();
    glShaderSource(v, 1, &vs, 0); glCompileShader(v); glShaderSource(f, 1, &fs, 0); glCompileShader(f);
    glAttachShader(pr, v); glAttachShader(pr, f); glBindAttribLocation(pr, 0, "p"); glLinkProgram(pr); glUseProgram(pr);
    glUniform4f(glGetUniformLocation(pr, "c"), 1, 0, 0, 1);
    float tri[] = { -1, -1, 3, -1, -1, 3 }; GLuint vao, vbo; glGenVertexArrays(1, &vao); glBindVertexArray(vao);
    glGenBuffers(1, &vbo); glBindBuffer(GL_ARRAY_BUFFER, vbo); glBufferData(GL_ARRAY_BUFFER, sizeof tri, tri, GL_STATIC_DRAW);
    glEnableVertexAttribArray(0); glVertexAttribPointer(0, 2, GL_FLOAT, 0, 0, 0);
    glEnable(GL_DEPTH_TEST); glEnable(GL_STENCIL_TEST);
    puts("draw msaa..."); fflush(stdout);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    puts("resolve blit..."); fflush(stdout);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, mfbo); glBindFramebuffer(GL_DRAW_FRAMEBUFFER, rfbo);
    glBlitFramebuffer(0, 0, W, H, 0, 0, W, H, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    glFlush(); glFinish();
    IOSurfaceLock(s, kIOSurfaceLockReadOnly, 0); unsigned char *px = IOSurfaceGetBaseAddress(s) + 32 * IOSurfaceGetBytesPerRow(s) + 32 * 4;
    printf("iosurface pixel BGRA %u %u %u %u glError %#x\n", px[0], px[1], px[2], px[3], glGetError()); IOSurfaceUnlock(s, kIOSurfaceLockReadOnly, 0);
    return 0;
}
