/* SPDX-License-Identifier: GPL-3.0-only
 *
 * air2nvvm as a library: what NVGMetal links so that a Metal function's AIR becomes, in its own process, the GLVC
 * NVIDIA's compiler takes (native/inproc/nvg_s3_compile.h), with no command, no file and no SPIR-V. The translation is
 * the command's, call for call (src/translate.cpp run(): the command is the same function with files), so everything the
 * command was measured with holds: tools/check_glvc_writer.sh and the GPU rounds.
 *
 * Built with -DAIR2NVVM_NO_MAIN into libair2nvvm.a (build.sh lib), linked with LLVM (18 or later). Each call has its
 * own LLVMContext; calls on different threads do not share LLVM state. */
#ifndef AIR2NVVM_API_H
#define AIR2NVVM_API_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

enum { AIR2NVVM_OK = 0, AIR2NVVM_REFUSED = 1, AIR2NVVM_BAD_ARGS = 2, AIR2NVVM_NO_MEMORY = 3 };

enum { AIR2NVVM_KERNEL = 0, AIR2NVVM_VERTEX = 1, AIR2NVVM_FRAGMENT = 2, AIR2NVVM_MESH = 3, AIR2NVVM_OBJECT = 4 };

/* The reflection's fields NVGMetal builds the pipeline from, so it parses no JSON. The fragment twin (fragment functions
 * only, has_twin 1) is the reflection's fragment_twin: what the function reads live (after --output-mask), in the
 * encodings of native/inproc/nvg_s3_twin.h (type: f32 0, i32 1, u32 2; interp: smooth 0, flat 1, noperspective 2; aux:
 * centroid 1), the same values the GPU rounds passed through the probe's twin strings. */
struct air2nvvm_twin_input { uint8_t location, size, read, type, interp, aux; };
/* A post-tessellation vertex function's (a tessellation evaluation stage's) reads of the control points, live after
 * optimization: per control point field, its location (the [[attribute(n)]] the patch_control_point<T> field has), its
 * component count and the components read (bit c). The evaluation twin of nvg_s3_tess.h is built from these. */
struct air2nvvm_patch_input { uint8_t location, size, read; };
struct air2nvvm_info {
    int stage;                     /* AIR2NVVM_KERNEL ... */
    uint32_t local[3];             /* the local size compiled in (kernel: from --local-size or 1,1,1) */
    uint32_t shared_bytes;         /* threadgroup memory of the function's own globals */
    int has_twin;
    unsigned n_twin;
    struct air2nvvm_twin_input twin[32];
    uint8_t frag_coord, point_coord;
    uint32_t builtins;             /* front facing 1, primitive id 2, sample id 4, layer 8, viewport index 16, barycentrics 512, no-perspective 1024 */
    uint32_t own_shared_bytes;     /* shared_bytes without the [[threadgroup(n)]] arguments (staticThreadgroupMemoryLength) */
    uint32_t max_total_threads;    /* the kernel's [[max_total_threads_per_threadgroup]], 0 when it has none */
    uint8_t fetch_mask;            /* fragment: bit n set when the function reads [[color(n)]] (framebuffer fetch) */
    uint8_t fetch_slot[8];         /* ... and the fragment texture slot (binding 32 + slot) where it reads that attachment's copy */
    int patch_kind;                /* vertex functions with [[patch(triangle|quad, n)]]: 1 triangle, 2 quad; 0 for any other function */
    uint32_t patch_control_points; /* ... and the n of that attribute */
    unsigned n_patch;              /* ... the control point fields it reads live */
    struct air2nvvm_patch_input patch[16];
    uint32_t viewport_index;       /* vertex or mesh: the function writes [[viewport_array_index]] */
    uint32_t raster_order_groups;  /* fragment: a pixel-ordered interlock (begin/end.psi) around the function */
    uint32_t stencil_export;       /* fragment: [[stencil]] output, emulated (push word 7 = the bit the draw writes, 0 = none) */
};

struct air2nvvm_out {
    struct air2nvvm_info info;
    uint8_t *bitcode; size_t bitcode_len;   /* the NVVM SOLID module (what -o x.bc writes) */
    uint8_t *glvc; size_t glvc_len;         /* the GLVC (what --glvc writes), when argv gave --templates and --dp-templates */
    char *reflect;                          /* the reflection JSON (what --reflect writes, without the newline) */
    char *error;                            /* on AIR2NVVM_REFUSED: "[category] message", the command's refusal */
    char *links;                            /* with --link-auto: "name=location,..." of the varyings the function uses, in
                                               its declaration order (pass it as --link to the other stage); else NULL */
};

/* air: a metallib, a wrapped .air bitcode file, raw bitcode or LLVM text, as the command reads from a file.
 * argv: the command's options (--entry, --local-size, --fc, --link, --templates, --dp-templates, --opt, --output-mask,
 * ...) with no program name, input path, -o, --glvc, --reflect or --classify. Every buffer of *out is malloc'd and
 * released by air2nvvm_out_free; *out is zeroed first, so freeing it after any return is safe. */
int air2nvvm_translate(const void *air, size_t air_len, int argc, const char *const *argv, struct air2nvvm_out *out);
void air2nvvm_out_free(struct air2nvvm_out *out);

/* The reflection of a visible ([[visible]] / [[stitchable]]) function `name` of the AIR, read from its !air.visible
 * entry, which is what MTLFunction's private -returnType / -arguments describe (CoreImage's CIKernelReflection reads
 * them for every CIKL kernel): one JSON object, malloc'd, the caller frees it; NULL when there is no such entry.
 *   {"ret":"float4","args":[{"name":"s","struct":0,"type":"float4"},
 *                           {"name":"_dst","struct":1,"type_name":"coreimage::Destination",
 *                            "fields":[{"name":"c","offset":0,"type":"float2"}]}]}
 * args come from the stitching arguments when the function has them (their order and names), else from the inputs. */
char *air2nvvm_visible_reflection(const void *air, size_t air_len, const char *name);

/* MTLFunction's vertexAttributes (a vertex function's [[attribute(n)]] inputs: [[stage_in]] fields, per-patch inputs and
 * patch_control_point<T> fields) and stageInputAttributes (a kernel's [[stage_in]] fields) for function `name`, from its
 * input metadata: one JSON array, malloc'd, the caller frees it; NULL when the AIR has no such function.
 *   [{"name":"pos","index":0,"type":"float2","active":1,"patch":0,"cp":0}, ...]
 * index: the attribute's location; active: the function uses the input; patch: a per-patch input (isPatchData); cp: a
 * control point field (isPatchControlPointData). Other functions, or no such inputs: []. */
char *air2nvvm_vertex_attributes(const void *air, size_t air_len, const char *name);

/* How many function constants (air.function_constants) the AIR declares and reads: what a pipeline of it needs
 * values for before it is what the app will run. 0 when none; -1 when the AIR cannot be read. */
int air2nvvm_function_constant_count(const void *air, size_t air_len);

/* MTLLinkedFunctions' functions / privateFunctions: the definitions in mods[0..n) (each a function's AIR, any form
 * air2nvvm_translate reads) that the module defining `entry` calls are linked into it (LLVM Linker, only what is
 * needed; their stage metadata is dropped). *out: the linked module as bitcode, malloc'd (the caller frees it), to
 * translate as the function's AIR. names (NULL, or n entries that may each be NULL): the name the callers of mods[i]'s
 * visible function use, when it is not the one in its AIR (MTLFunctionDescriptor.specializedName). On
 * AIR2NVVM_REFUSED, *error (malloc'd) says why. */
int air2nvvm_link(const void *air, size_t air_len, const char *entry, const void *const *mods, const size_t *lens,
                  const char *const *names, int n, uint8_t **out, size_t *out_len, char **error);

#ifdef __cplusplus
}
#endif
#endif
