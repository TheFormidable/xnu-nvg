/* SPDX-License-Identifier: GPL-3.0-only
 * The fragment twin of an input interface, as SPIR-V 1.0 (see nvg_s3_twin.h). */
#include "nvg_s3_twin.h"
#include <string.h>

enum {
    OpCapability = 17, OpMemoryModel = 14, OpEntryPoint = 15, OpExecutionMode = 16, OpDecorate = 71, OpTypeVoid = 19,
    OpTypeBool = 20, OpTypeInt = 21, OpTypeFloat = 22, OpTypeVector = 23, OpTypePointer = 32, OpTypeFunction = 33,
    OpConstant = 43, OpVariable = 59, OpFunction = 54, OpFunctionEnd = 56, OpLabel = 248, OpLoad = 61, OpStore = 62,
    OpCompositeConstruct = 80, OpCompositeExtract = 81, OpBitcast = 124, OpBitwiseXor = 198, OpSelect = 169,
    OpReturn = 253, OpTypeArray = 28,
    OpAccessChain = 65,
};
enum { DecBuiltIn = 11, DecNoPerspective = 13, DecFlat = 14, DecCentroid = 16, DecSample = 17, DecLocation = 30, DecIndex = 32 };
enum { BiPrimitiveId = 7, BiLayer = 9, BiViewportIndex = 10, BiFragCoord = 15, BiPointCoord = 16, BiFrontFacing = 17,
       BiSampleId = 18, BiSampleMask = 20, BiFragDepth = 22,
       BiBaryCoord = 5286, BiBaryCoordNoPersp = 5287 };
enum { CapShader = 1, CapGeometry = 2, CapSampleRateShading = 35, CapMultiViewport = 57, CapFragmentBarycentric = 5284 };
enum { OpExtension = 10 };
enum { SCInput = 1, SCOutput = 3 };

struct w { uint32_t *p; size_t n, cap; uint32_t id; };
static void put(struct w *w, uint32_t v) { if (w->n < w->cap) w->p[w->n] = v; w->n++; }
static void op(struct w *w, unsigned code, unsigned nwords) { put(w, (uint32_t)nwords << 16 | code); }
static void op2(struct w *w, unsigned c, uint32_t a) { op(w, c, 2); put(w, a); }
static void op3(struct w *w, unsigned c, uint32_t a, uint32_t b) { op(w, c, 3); put(w, a); put(w, b); }
static void op4(struct w *w, unsigned c, uint32_t a, uint32_t b, uint32_t d) { op(w, c, 4); put(w, a); put(w, b); put(w, d); }
static void op5(struct w *w, unsigned c, uint32_t a, uint32_t b, uint32_t d, uint32_t e) {
    op(w, c, 5); put(w, a); put(w, b); put(w, d); put(w, e);
}

/* sections are written into separate buffers and joined, since ids for types are only known once every input is seen */
enum { S_CAP, S_ENTRY, S_DEC, S_TYPES, S_BODY, S_COUNT };

size_t nvg_s3_twin_spirv(const struct nvg_s3_twin_spec *s, uint32_t *out, size_t cap) {
    if (s->n_inputs > NVG_S3_TWIN_MAX_INPUTS || s->out_type > NVG_S3_TWIN_U32 || s->out_size < 1 || s->out_size > 4 || s->n_extra > 7 ||
        (s->frag_coord & ~15u) || (s->point_coord & ~3u))
        return 0;
    for (unsigned e = 0; e < s->n_extra; e++)
        if (s->extra_type[e] > NVG_S3_TWIN_U32 || s->extra_size[e] > 4) return 0;
    uint32_t locs = 0;
    for (unsigned i = 0; i < s->n_inputs; i++) {
        const struct nvg_s3_twin_input *in = &s->in[i];
        if (in->location >= 32 || in->size < 1 || in->size > 4 || !in->read || (in->read >> in->size) ||
            in->type > NVG_S3_TWIN_U32 || in->interp > NVG_S3_TWIN_NOPERSPECTIVE || (in->aux & ~3u) ||
            (in->type != NVG_S3_TWIN_F32 && in->interp != NVG_S3_TWIN_FLAT) || (locs >> in->location & 1))
            return 0;
        locs |= 1u << in->location;
    }
    uint32_t buf[S_COUNT][1024];
    struct w sec[S_COUNT];
    for (int i = 0; i < S_COUNT; i++) sec[i] = (struct w){ buf[i], 0, 1024, 0 };
    uint32_t id = 1;
#define NEW() (id++)
    /* types */
    uint32_t t_void = NEW(), t_fn = NEW(), t_bool = NEW(), t_u32 = NEW(), t_i32 = NEW(), t_f32 = NEW();
    uint32_t t_vec[3][5] = { { 0 } }, p_in[3][5] = { { 0 } }, p_out = NEW();
    struct w *T = &sec[S_TYPES];
    op2(T, OpTypeVoid, t_void); op3(T, OpTypeFunction, t_fn, t_void); op2(T, OpTypeBool, t_bool);
    op4(T, OpTypeInt, t_u32, 32, 0); op4(T, OpTypeInt, t_i32, 32, 1); op3(T, OpTypeFloat, t_f32, 32);
    uint32_t scalar[3] = { t_f32, t_i32, t_u32 };
    for (int t = 0; t < 3; t++) t_vec[t][1] = scalar[t];
#define VEC(t, n) (t_vec[t][n] ? t_vec[t][n] : (t_vec[t][n] = NEW(), op4(T, OpTypeVector, t_vec[t][n], scalar[t], n), t_vec[t][n]))
#define PIN(t, n) (p_in[t][n] ? p_in[t][n] : (p_in[t][n] = NEW(), op4(T, OpTypePointer, p_in[t][n], SCInput, VEC(t, n)), p_in[t][n]))
    uint32_t c0 = NEW(), c1 = NEW();
    op4(T, OpConstant, t_u32, c0, 0); op4(T, OpConstant, t_u32, c1, 1);
    op4(T, OpTypePointer, p_out, SCOutput, VEC(s->out_type, s->out_size));
    /* variables, their decorations, and the body's reads */
    uint32_t iface[NVG_S3_TWIN_MAX_INPUTS + 24]; unsigned ni = 0;
    uint32_t main_id = NEW(), label = NEW();
    struct w *D = &sec[S_DEC], *B = &sec[S_BODY];
    uint32_t acc = c0;
    uint32_t caps = 1u << 0;   /* bit 0 Shader, 1 Geometry, 2 SampleRateShading, 3 MultiViewport, 4 FragmentBarycentric */
    /* a read of component c of a loaded value v of type t and size n, xored into acc */
    #define XOR_IN(v, t, n, c) do { \
        uint32_t x_ = (n) > 1 ? NEW() : (v); \
        if ((n) > 1) op5(B, OpCompositeExtract, scalar[t], x_, (v), (c)); \
        if ((t) != NVG_S3_TWIN_U32) { uint32_t b_ = NEW(); op4(B, OpBitcast, t_u32, b_, x_); x_ = b_; } \
        uint32_t a_ = NEW(); op5(B, OpBitwiseXor, t_u32, a_, acc, x_); acc = a_; } while (0)
    for (unsigned i = 0; i < s->n_inputs; i++) {
        const struct nvg_s3_twin_input *in = &s->in[i];
        uint32_t ptr = PIN(in->type, in->size), var = NEW(), v = NEW();
        op4(T, OpVariable, ptr, var, SCInput);
        iface[ni++] = var;
        op4(D, OpDecorate, var, DecLocation, in->location);
        if (in->interp == NVG_S3_TWIN_FLAT) op3(D, OpDecorate, var, DecFlat);
        if (in->interp == NVG_S3_TWIN_NOPERSPECTIVE) op3(D, OpDecorate, var, DecNoPerspective);
        if (in->aux & NVG_S3_TWIN_CENTROID) op3(D, OpDecorate, var, DecCentroid);
        if (in->aux & NVG_S3_TWIN_SAMPLE) { op3(D, OpDecorate, var, DecSample); caps |= 4; }
        op4(B, OpLoad, VEC(in->type, in->size), v, var);
        for (unsigned c = 0; c < in->size; c++) if (in->read >> c & 1) XOR_IN(v, in->type, in->size, c);
    }
    struct { uint32_t on; unsigned bi, type, size, cap; } bis[] = {
        { s->frag_coord, BiFragCoord, NVG_S3_TWIN_F32, 4, 0 }, { s->point_coord, BiPointCoord, NVG_S3_TWIN_F32, 2, 0 },
        { s->builtins & NVG_S3_TWIN_PRIMITIVE_ID, BiPrimitiveId, NVG_S3_TWIN_I32, 1, 2 },
        { s->builtins & NVG_S3_TWIN_SAMPLE_ID, BiSampleId, NVG_S3_TWIN_I32, 1, 4 },
        { s->builtins & NVG_S3_TWIN_LAYER, BiLayer, NVG_S3_TWIN_I32, 1, 2 },
        { s->builtins & NVG_S3_TWIN_VIEWPORT_INDEX, BiViewportIndex, NVG_S3_TWIN_I32, 1, 8 },
        /* barycentrics: NVIDIA reads each of the three components (CPU oracle 15-dic): all three, as a vec3 */
        { s->builtins & NVG_S3_TWIN_BARY ? 7u : 0u, BiBaryCoord, NVG_S3_TWIN_F32, 3, 16 },
        { s->builtins & NVG_S3_TWIN_BARY_NOPERSP ? 7u : 0u, BiBaryCoordNoPersp, NVG_S3_TWIN_F32, 3, 16 } };
    for (size_t b = 0; b < sizeof bis / sizeof bis[0]; b++) {
        if (!bis[b].on) continue;
        uint32_t ptr = PIN(bis[b].type, bis[b].size), var = NEW(), v = NEW();
        op4(T, OpVariable, ptr, var, SCInput);
        iface[ni++] = var;
        op4(D, OpDecorate, var, DecBuiltIn, bis[b].bi);
        if (bis[b].type != NVG_S3_TWIN_F32) op3(D, OpDecorate, var, DecFlat);   /* VUID-StandaloneSpirv-Flat-04744 */
        caps |= bis[b].cap;
        op4(B, OpLoad, VEC(bis[b].type, bis[b].size), v, var);
        uint32_t mask = bis[b].size == 1 ? 1 : bis[b].on;
        for (unsigned c = 0; c < bis[b].size; c++) if (mask >> c & 1) XOR_IN(v, bis[b].type, bis[b].size, c);
    }
    if (s->builtins & NVG_S3_TWIN_FRONT_FACING) {
        uint32_t pb = NEW(), var = NEW(), v = NEW(), x = NEW(), a = NEW();
        op4(T, OpTypePointer, pb, SCInput, t_bool);
        op4(T, OpVariable, pb, var, SCInput);
        iface[ni++] = var;
        op4(D, OpDecorate, var, DecBuiltIn, BiFrontFacing);
        op4(B, OpLoad, t_bool, v, var);
        op(B, OpSelect, 6); put(B, t_u32); put(B, x); put(B, v); put(B, c1); put(B, c0);
        op5(B, OpBitwiseXor, t_u32, a, acc, x); acc = a;
    }
    /* a real fragment that writes depth or the sample mask: the twin writes them too (K1 14-dic, Brave's GPU process:
     * the keys of a twin without the depth output were refused with the real fragment of a depth pipeline) */
    if (s->builtins & NVG_S3_TWIN_WRITES_DEPTH) {
        uint32_t pf = NEW(), var = NEW(), v = NEW();
        op4(T, OpTypePointer, pf, SCOutput, t_f32);
        op4(T, OpVariable, pf, var, SCOutput);
        iface[ni++] = var;
        op4(D, OpDecorate, var, DecBuiltIn, BiFragDepth);
        op4(B, OpBitcast, t_f32, v, acc);
        op3(B, OpStore, var, v);
    }
    if (s->builtins & NVG_S3_TWIN_WRITES_SAMPLE_MASK) {
        uint32_t ta = NEW(), pa = NEW(), pe = NEW(), var = NEW(), el = NEW();
        op4(T, OpTypeArray, ta, t_u32, c1);
        op4(T, OpTypePointer, pa, SCOutput, ta);
        op4(T, OpTypePointer, pe, SCOutput, t_u32);
        op4(T, OpVariable, pa, var, SCOutput);
        iface[ni++] = var;
        op4(D, OpDecorate, var, DecBuiltIn, BiSampleMask);
        op5(B, OpAccessChain, pe, el, var, c0);
        op3(B, OpStore, el, acc);
    }
    /* dual-source blending: the real fragment writes color(0) index(1), the twin too, with location 0's type (K1 14-dic,
     * Brave's GPU process: 3 of 4 refused fragments wrote both sources of a one-attachment pipeline, section 45's output
     * mask 0xff where the accepted ones had 0x0f) */
    if (s->builtins & NVG_S3_TWIN_DUAL_SOURCE) {
        uint32_t var = NEW(), o = acc;
        op4(T, OpVariable, p_out, var, SCOutput);
        iface[ni++] = var;
        op4(D, OpDecorate, var, DecLocation, 0);
        op(D, OpDecorate, 4); put(D, var); put(D, DecIndex); put(D, 1);
        if (s->out_type != NVG_S3_TWIN_U32) { uint32_t b = NEW(); op4(B, OpBitcast, scalar[s->out_type], b, acc); o = b; }
        if (s->out_size > 1) {
            uint32_t cc = NEW();
            op(B, OpCompositeConstruct, 3 + s->out_size); put(B, VEC(s->out_type, s->out_size)); put(B, cc);
            for (unsigned c = 0; c < s->out_size; c++) put(B, o);
            o = cc;
        }
        op3(B, OpStore, var, o);
    }
    /* the outputs: acc as each output's type, replicated; location 0 and then the extra colour attachments' */
    for (unsigned k = 0; k <= s->n_extra; k++) {
        unsigned ot = k ? s->extra_type[k - 1] : s->out_type, os = k ? s->extra_size[k - 1] : s->out_size;
        if (!os) continue;
        uint32_t pout = k ? NEW() : p_out, ovar = NEW();
        if (k) op4(T, OpTypePointer, pout, SCOutput, VEC(ot, os));
        op4(T, OpVariable, pout, ovar, SCOutput);
        iface[ni++] = ovar;
        op4(D, OpDecorate, ovar, DecLocation, k);
        uint32_t o = acc;
        if (ot != NVG_S3_TWIN_U32) { uint32_t b = NEW(); op4(B, OpBitcast, scalar[ot], b, acc); o = b; }
        if (os > 1) {
            uint32_t cc = NEW();
            op(B, OpCompositeConstruct, 3 + os); put(B, VEC(ot, os)); put(B, cc);
            for (unsigned c = 0; c < os; c++) put(B, o);
            o = cc;
        }
        op3(B, OpStore, ovar, o);
    }
    op(B, OpReturn, 1);
    op(B, OpFunctionEnd, 1);
    /* capabilities, memory model, entry point, execution mode */
    struct w *C = &sec[S_CAP];
    op2(C, OpCapability, CapShader);
    if (caps & 2) op2(C, OpCapability, CapGeometry);
    if (caps & 4) op2(C, OpCapability, CapSampleRateShading);
    if (caps & 8) op2(C, OpCapability, CapMultiViewport);
    if (caps & 16) {
        op2(C, OpCapability, CapFragmentBarycentric);
        static const char ext[] = "SPV_KHR_fragment_shader_barycentric";   /* 35 bytes + NUL: 9 words */
        uint32_t wds[9] = { 0 }; memcpy(wds, ext, sizeof ext);
        op(C, OpExtension, 10); for (int i = 0; i < 9; i++) put(C, wds[i]);
    }
    op3(C, OpMemoryModel, 0, 1);
    struct w *E = &sec[S_ENTRY];
    op(E, OpEntryPoint, 3 + 2 + ni); put(E, 4); put(E, main_id); put(E, 0x6e69616d); put(E, 0);   /* "main\0" */
    for (unsigned i = 0; i < ni; i++) put(E, iface[i]);
    op3(E, OpExecutionMode, main_id, 7);   /* OriginUpperLeft */
    if (s->builtins & NVG_S3_TWIN_WRITES_DEPTH) op3(E, OpExecutionMode, main_id, 12);   /* DepthReplacing */
    for (int i = 0; i < S_COUNT; i++) if (sec[i].n > sec[i].cap) return 0;
    /* header, then the sections in module order, the function's opening between types and body */
    struct w o_ = { out, 0, cap, 0 };
    put(&o_, 0x07230203); put(&o_, 0x00010000); put(&o_, 0); put(&o_, id); put(&o_, 0);
    for (int i = S_CAP; i <= S_TYPES; i++) for (size_t k = 0; k < sec[i].n; k++) put(&o_, sec[i].p[k]);
    op5(&o_, OpFunction, t_void, main_id, 0, t_fn);
    op2(&o_, OpLabel, label);
    for (size_t k = 0; k < sec[S_BODY].n; k++) put(&o_, sec[S_BODY].p[k]);
    return o_.n;
}
