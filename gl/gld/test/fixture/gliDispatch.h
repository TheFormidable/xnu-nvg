/* A fixture in the shape of the SDK's OpenGL/gliDispatch.h (hand-written for the host test; not Apple's file). */
#ifndef FIXTURE_GLI_DISPATCH_H
#define FIXTURE_GLI_DISPATCH_H
#include "fixture_types.h"
typedef struct GLIFunctionDispatchRec {
    void (*accum)(GLIContext ctx, GLenum op, GLfloat value);
    void (*clear_color)(GLIContext ctx, GLfloat r, GLfloat g, GLfloat b, GLfloat a);   // trailing comment
    GLenum (*get_error)(GLIContext ctx);
    void (*vertex3fv)(GLIContext ctx, const GLfloat *v);
    void (*multi_a)(GLIContext ctx,
                    GLenum target,   /* split over lines */
                    const GLfloat m[16]);
    GLboolean (*is_texture)(GLIContext ctx, GLuint);                       /* unnamed parameter */
    const GLubyte * (*get_string)(GLIContext ctx, GLenum name);
    void (*apple_only)(GLIContext ctx, GLint x);                           /* no GL name reaches it */
    void (*tex_a)(GLIContext ctx, GLenum t, GLint a);
    void (*bind_vertex_array)(GLIContext ctx, GLuint array);          /* only gl3.h names it */
    void (*gen_samplers)(GLIContext ctx, GLsizei n, GLuint *samplers);  /* only gl3.h names it */
    void (*finish_fence)(GLIContext ctx, GLuint fence);                 /* only glFinishFenceAPPLE */
    void (*bind_buffer_ARB)(GLIContext ctx, GLuint b);                  /* glBindBuffer exists, no other member has it */
    void (*is_query_ARB)(GLIContext ctx, GLuint q);                     /* glIsQuery is already another member's */
    void (*is_query)(GLIContext ctx, GLuint q);
    void (*twin)(GLIContext ctx, GLint x);                              /* glTwinARB and glTwinEXT: ambiguous */
} GLIFunctionDispatch;
#endif
