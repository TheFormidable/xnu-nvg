// SPDX-License-Identifier: GPL-3.0-only
// The entry points OpenGL.framework does not export (nvggl_extra.h), in this process only and without installing
// anything: NVGGL_APPLE=1 keeps the installed NVGGL out, and the checkout's libnvggl_nv.dylib takes this app's CGL
// context. Looks them up as SDL (dlsym) and LWJGL (CFBundle) do and draws with them: persistent glBufferStorage and
// glMultiDrawArraysIndirect with a base instance, before and after a context switch, and DSA on framebuffer 0 (a view
// in a window never shown gives the context a drawable).
//   extra_probe <libnvggl_nv.dylib>
#import <Cocoa/Cocoa.h>
#include <OpenGL/OpenGL.h>
#include <OpenGL/gl3.h>
#include <dlfcn.h>
#include <stdarg.h>

static void say(const char *fmt, ...)
{
    va_list a;
    va_start(a, fmt);
    vfprintf(stderr, fmt, a);
    va_end(a);
    fputc('\n', stderr);
}
static int fails;
#define OK(c, what) do { int ok_ = !!(c); printf("%s %s\n", ok_ ? "ok  " : "FAIL", what); fails += !ok_; } while (0)

static GLuint shader(GLenum t, const char *src)
{
    GLuint s = glCreateShader(t);
    glShaderSource(s, 1, &src, NULL);
    glCompileShader(s);
    return s;
}
static int has_ext(const char *name)
{
    GLint n = 0;
    glGetIntegerv(GL_NUM_EXTENSIONS, &n);
    for (GLint i = 0; i < n; i++)
        if (!strcmp((const char *) glGetStringi(GL_EXTENSIONS, (GLuint) i), name))
            return 1;
    return 0;
}

int main(int argc, char **argv)
{
    setvbuf(stdout, NULL, _IONBF, 0);
    setenv("NVGGL_APPLE", "1", 1);
    void *lib = argc > 1 ? dlopen(argv[1], RTLD_NOW) : NULL;
    void (*init)(void (*)(const char *, ...), int) = lib ? dlsym(lib, "nvggl_nv_init") : NULL;
    if (!init) {
        printf("EXTRA_PROBE FAIL dylib: %s\n", argc > 1 ? dlerror() : "usage: extra_probe <libnvggl_nv.dylib>");
        return 1;
    }
    init(say, 0);
    CGLPixelFormatAttribute at[] = { kCGLPFAAccelerated, kCGLPFAOpenGLProfile,
                                     (CGLPixelFormatAttribute) kCGLOGLPVersion_GL4_Core, 0 };
    CGLPixelFormatObj pf = NULL;
    CGLContextObj a = NULL, b = NULL;
    GLint npf = 0;
    void (*after)(const char *) = dlsym(lib, "nvggl_nv_after_update");
    [NSApplication sharedApplication];
    NSOpenGLPixelFormatAttribute na[] = { NSOpenGLPFAAccelerated, NSOpenGLPFADoubleBuffer, NSOpenGLPFAOpenGLProfile,
                                          NSOpenGLProfileVersion4_1Core, 0 };
    NSWindow *win = [[NSWindow alloc] initWithContentRect:NSMakeRect(0, 0, 64, 64) styleMask:NSWindowStyleMaskBorderless
                                                  backing:NSBackingStoreBuffered defer:NO];
    NSOpenGLView *view = [[NSOpenGLView alloc] initWithFrame:NSMakeRect(0, 0, 64, 64)
                                                 pixelFormat:[[NSOpenGLPixelFormat alloc] initWithAttributes:na]];
    view.wantsBestResolutionOpenGLSurface = NO;
    win.contentView = view;
    [view.openGLContext makeCurrentContext];
    a = view.openGLContext.CGLContextObj;
    /* the window is never ordered on screen, so it has no surface to size framebuffer 0 from: say its size */
    const GLint dim[2] = { 64, 64 };
    CGLSetParameter(a, kCGLCPSurfaceBackingSize, dim);
    CGLEnable(a, kCGLCESurfaceBackingSize);
    if (after)
        after("gldAttachDrawable");
    if (!after || !a || CGLChoosePixelFormat(at, &pf, &npf) || CGLCreateContext(pf, NULL, &b)) {
        printf("EXTRA_PROBE FAIL no context\n");
        return 1;
    }
    printf("renderer \"%s\"\n", (const char *) glGetString(GL_RENDERER));
    OK(has_ext("GL_ARB_multi_draw_indirect"), "lists GL_ARB_multi_draw_indirect");
    OK(has_ext("GL_ARB_base_instance"), "lists GL_ARB_base_instance");
    OK(has_ext("GL_ARB_buffer_storage"), "lists GL_ARB_buffer_storage");
    void *gl = dlopen("/System/Library/Frameworks/OpenGL.framework/OpenGL", RTLD_LAZY);
    CFBundleRef bundle = CFBundleGetBundleWithIdentifier(CFSTR("com.apple.opengl"));
    void (*storage)(GLenum, GLsizeiptr, const void *, GLbitfield) = dlsym(gl, "glBufferStorage");
    void (*multi)(GLenum, const void *, GLsizei, GLsizei) = dlsym(gl, "glMultiDrawArraysIndirect");
    OK(storage && multi, "dlsym gives the unexported entry points");
    OK(bundle && CFBundleGetFunctionPointerForName(bundle, CFSTR("glMultiDrawArraysIndirect")) == (void *) multi,
       "CFBundle gives the same");
    OK(!dlsym(gl, "glNamedFramebufferTextureEXT"), "an EXT framebuffer-name entry point stays out");
    /* DSA on framebuffer 0, which is NVGGL's: clear it by name, blit it into an FBO, read its attachment */
    OK(has_ext("GL_ARB_direct_state_access"), "lists GL_ARB_direct_state_access");
    void (*clear_named)(GLuint, GLenum, GLint, const GLfloat *) = dlsym(gl, "glClearNamedFramebufferfv");
    void (*blit_named)(GLuint, GLuint, GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLbitfield, GLenum) =
        dlsym(gl, "glBlitNamedFramebuffer");
    GLenum (*check_named)(GLuint, GLenum) = dlsym(gl, "glCheckNamedFramebufferStatus");
    void (*draw_named)(GLuint, GLenum) = dlsym(gl, "glNamedFramebufferDrawBuffer");
    OK(clear_named && blit_named && check_named && draw_named, "dlsym gives the DSA entry points");
    if (clear_named && blit_named && check_named && draw_named) {
        GLuint dfbo, drb;
        glGenFramebuffers(1, &dfbo);
        glBindFramebuffer(GL_FRAMEBUFFER, dfbo);
        glGenRenderbuffers(1, &drb);
        glBindRenderbuffer(GL_RENDERBUFFER, drb);
        glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, 64, 64);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, drb);
        const GLfloat blue[] = { 0, 0, 1, 1 };
        unsigned char px[4] = { 0 };
        void (*att_named)(GLuint, GLenum, GLenum, GLint *) = dlsym(gl, "glGetNamedFramebufferAttachmentParameteriv");
        GLint kind = 0;
        if (att_named)
            att_named(0, GL_BACK, GL_FRAMEBUFFER_ATTACHMENT_OBJECT_TYPE, &kind);
        OK(kind == GL_RENDERBUFFER, "framebuffer 0 by name is NVGGL's FBO");
        draw_named(0, GL_BACK);
        clear_named(0, GL_COLOR, 0, blue);
        blit_named(0, dfbo, 0, 0, 64, 64, 0, 0, 64, 64, GL_COLOR_BUFFER_BIT, GL_NEAREST);
        glReadPixels(8, 8, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px);
        const GLenum e = glGetError();
        printf("     framebuffer 0 by name: %u,%u,%u error 0x%x\n", px[0], px[1], px[2], e);
        OK(px[2] == 255 && !px[0] && !e && check_named(0, GL_DRAW_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE,
           "framebuffer 0 by name is the app's");
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
    }
    if (!storage || !multi) {
        printf("EXTRA_PROBE FAIL %d\n", fails);
        return 1;
    }
    GLuint fbo, rb, vao, buf[2], prog = glCreateProgram();
    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glGenRenderbuffers(1, &rb);
    glBindRenderbuffer(GL_RENDERBUFFER, rb);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, 64, 64);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, rb);
    glAttachShader(prog, shader(GL_VERTEX_SHADER, "#version 410 core\nlayout(location=0) in vec2 p;layout(location=1) in "
                                "vec3 k;out vec3 v;void main(){v=k;gl_Position=vec4(p,0,1);}"));
    glAttachShader(prog, shader(GL_FRAGMENT_SHADER, "#version 410 core\nin vec3 v;out vec4 c;void main(){c=vec4(v,1);}"));
    glLinkProgram(prog);
    glUseProgram(prog);
    glGenVertexArrays(1, &vao);
    glBindVertexArray(vao);
    glGenBuffers(2, buf);
    const float data[] = { -1, -1, 0, -1, -1, 1,   0, -1, 1, -1, 0, 1,   /* two triangles */
                           1, 0, 0,   0, 1, 0 };                       /* per instance: red, green */
    glBindBuffer(GL_ARRAY_BUFFER, buf[0]);
    const GLbitfield persist = GL_MAP_WRITE_BIT | 0x40 /* PERSISTENT */ | 0x80 /* COHERENT */;
    storage(GL_ARRAY_BUFFER, sizeof data, NULL, persist);
    void *map = glMapBufferRange(GL_ARRAY_BUFFER, 0, sizeof data, persist);
    OK(map, "persistent map");
    if (map)
        memcpy(map, data, sizeof data);
    glVertexAttribPointer(0, 2, GL_FLOAT, 0, 0, 0);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(1, 3, GL_FLOAT, 0, 0, (void *) (12 * sizeof(float)));
    glEnableVertexAttribArray(1);
    glVertexAttribDivisor(1, 1);
    const GLuint cmd[2][4] = { { 3, 1, 0, 0 }, { 3, 1, 3, 1 } };   /* count, instances, first, base instance */
    glBindBuffer(0x8F3F /* DRAW_INDIRECT_BUFFER */, buf[1]);
    glBufferData(0x8F3F, sizeof cmd, cmd, GL_STATIC_DRAW);
    glViewport(0, 0, 64, 64);
    for (int pass = 0; pass < 2; pass++) {
        unsigned char l[4] = { 0 }, r[4] = { 0 };
        glClear(GL_COLOR_BUFFER_BIT);
        multi(GL_TRIANGLES, NULL, 2, 0);
        glReadPixels(8, 8, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, l);
        glReadPixels(40, 8, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, r);
        const GLenum e = glGetError();
        printf("     pass %d: left %u,%u,%u right %u,%u,%u error 0x%x\n", pass, l[0], l[1], l[2], r[0], r[1], r[2], e);
        OK(l[0] == 255 && !l[1] && !r[0] && r[1] == 255 && !e,
           pass ? "multi-draw after a context switch" : "multi-draw with base instance");
        CGLSetCurrentContext(b);
        glClear(GL_COLOR_BUFFER_BIT);
        CGLSetCurrentContext(a);
    }
    printf("EXTRA_PROBE %s %d\n", fails ? "FAIL" : "PASS", fails);
    return fails != 0;
}
