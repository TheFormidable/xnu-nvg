/* A fixture in the shape of the SDK's OpenGL/CGLMacro.h (hand-written for the host test; not Apple's file). */
#define glAccum(op, value) \
    (cgl_ctx->disp.accum)(cgl_ctx->rend, op, value)
#define glClearColor(r,g,b,a) cgl_ctx->disp.clear_color(cgl_ctx->rend, r,g,b,a)
#define glGetError() (cgl_ctx->disp.get_error)(cgl_ctx->rend)
#define glVertex3fv(v) (cgl_ctx->disp.vertex3fv)(cgl_ctx->rend, v)
#define glMultiA(target, m) (cgl_ctx->disp.multi_a)(cgl_ctx->rend, target, m)
#define glIsTexture(t) (cgl_ctx->disp.is_texture)(cgl_ctx->rend, t)
#define glGetString(name) (cgl_ctx->disp.get_string)(cgl_ctx->rend, name)
#define glTexA(t, a) (cgl_ctx->disp.tex_a)(cgl_ctx->rend, t, a)
#define glTexAEXT(t, a) (cgl_ctx->disp.tex_a)(cgl_ctx->rend, t, a)
#define glIsQuery(q) (cgl_ctx->disp.is_query)(cgl_ctx->rend, q)
