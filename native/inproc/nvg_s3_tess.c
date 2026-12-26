/* SPDX-License-Identifier: GPL-3.0-only
 * The vertex, control and evaluation-twin stages of a tessellated pipeline as SPIR-V 1.5 (see nvg_s3_tess.h). */
#include "nvg_s3_tess.h"
#include <stdlib.h>
#include <string.h>

enum {
    OpExtInstImport = 11, OpExtInst = 12, OpMemoryModel = 14, OpEntryPoint = 15, OpExecutionMode = 16, OpCapability = 17,
    OpTypeVoid = 19, OpTypeBool = 20, OpTypeInt = 21, OpTypeFloat = 22, OpTypeVector = 23, OpTypeArray = 28,
    OpTypeRuntimeArray = 29, OpTypeStruct = 30, OpTypePointer = 32, OpTypeFunction = 33, OpConstant = 43, OpFunction = 54,
    OpFunctionEnd = 56, OpVariable = 59, OpLoad = 61, OpStore = 62, OpAccessChain = 65, OpDecorate = 71,
    OpMemberDecorate = 72, OpVectorExtractDynamic = 77, OpCompositeConstruct = 80, OpCompositeExtract = 81,
    OpConvertUToPtr = 120, OpBitcast = 124, OpIAdd = 128, OpIMul = 132, OpFMul = 133, OpIEqual = 170,
    OpShiftRightLogical = 194, OpBitwiseXor = 198, OpBitwiseAnd = 199, OpSelectionMerge = 247, OpLabel = 248,
    OpBranch = 249, OpBranchConditional = 250, OpReturn = 253,
};
enum { DecBlock = 2, DecArrayStride = 6, DecBuiltIn = 11, DecFlat = 14, DecPatch = 15, DecLocation = 30, DecOffset = 35 };
enum { BiPosition = 0, BiPrimitiveId = 7, BiInvocationId = 8, BiTessLevelOuter = 11, BiTessLevelInner = 12, BiTessCoord = 13 };
enum { SCInput = 1, SCOutput = 3, SCPushConstant = 9, SCPhysical = 5349 };
enum { ModVertex = 0, ModControl = 1, ModEval = 2 };

#define SECW 32768
enum { S_HEAD, S_DEC, S_TYPES, S_BODY, S_COUNT };
#define MAX_CACHE 512

struct ctx {
    uint32_t *sec[S_COUNT]; size_t n[S_COUNT];
    uint32_t id, scalar[3];
    struct { uint32_t code, a, b, id; } cache[MAX_CACHE]; unsigned ncache;
    uint32_t iface[2 * NVG_S3_TESS_MAX_ATTRS + 64]; unsigned ni;
    int bad;
};
static void put(struct ctx *c, int s, uint32_t v) { if (c->n[s] < SECW) c->sec[s][c->n[s]++] = v; else c->bad = 1; }
static void ins(struct ctx *c, int s, unsigned code, unsigned nops, const uint32_t *ops) {
    put(c, s, (uint32_t)(nops + 1) << 16 | code);
    for (unsigned i = 0; i < nops; i++) put(c, s, ops[i]);
}
#define INS(c, s, code, ...) do { const uint32_t o_[] = { __VA_ARGS__ }; ins(c, s, code, sizeof o_ / sizeof o_[0], o_); } while (0)
static uint32_t NEW(struct ctx *c) { return c->id++; }

/* a cached type or constant: (code, a, b) */
static uint32_t tid(struct ctx *c, unsigned code, uint32_t a, uint32_t b) {
    for (unsigned i = 0; i < c->ncache; i++)
        if (c->cache[i].code == code && c->cache[i].a == a && c->cache[i].b == b) return c->cache[i].id;
    if (c->ncache == MAX_CACHE) { c->bad = 1; return 0; }
    uint32_t id = NEW(c);
    c->cache[c->ncache].code = code; c->cache[c->ncache].a = a; c->cache[c->ncache].b = b; c->cache[c->ncache++].id = id;
    switch (code) {
    case OpTypeVoid: case OpTypeBool: INS(c, S_TYPES, code, id); break;
    case OpTypeFloat: INS(c, S_TYPES, code, id, a); break;
    case OpTypeInt: case OpTypeVector: case OpTypeArray: case OpTypePointer: INS(c, S_TYPES, code, id, a, b); break;
    case OpTypeRuntimeArray: INS(c, S_TYPES, code, id, a); break;
    case OpTypeFunction: INS(c, S_TYPES, code, id, a); break;
    case OpConstant: INS(c, S_TYPES, code, a, id, b); break;
    }
    return id;
}
#define U32(c) tid(c, OpTypeInt, 32, 0)
#define F32(c) tid(c, OpTypeFloat, 32, 0)
#define KU(c, v) tid(c, OpConstant, U32(c), (v))
static uint32_t scalar(struct ctx *c, unsigned t) { return t == NVG_S3_TWIN_F32 ? F32(c) : tid(c, OpTypeInt, 32, t == NVG_S3_TWIN_I32); }
static uint32_t vec(struct ctx *c, unsigned t, unsigned n) { return n == 1 ? scalar(c, t) : tid(c, OpTypeVector, scalar(c, t), n); }
static uint32_t ptr(struct ctx *c, unsigned sc, uint32_t to) { return tid(c, OpTypePointer, sc, to); }
static uint32_t var(struct ctx *c, unsigned sc, uint32_t type, int iface) {
    uint32_t v = NEW(c);
    INS(c, S_TYPES, OpVariable, ptr(c, sc, type), v, sc);
    if (iface) { if (c->ni < sizeof c->iface / sizeof c->iface[0]) c->iface[c->ni++] = v; else c->bad = 1; }
    return v;
}
static uint32_t body1(struct ctx *c, unsigned code, uint32_t type, uint32_t a) {
    uint32_t r = NEW(c); INS(c, S_BODY, code, type, r, a); return r;
}
static uint32_t body2(struct ctx *c, unsigned code, uint32_t type, uint32_t a, uint32_t b) {
    uint32_t r = NEW(c); INS(c, S_BODY, code, type, r, a, b); return r;
}

static int check_spec(const struct nvg_s3_tess_spec *s) {
    if (!s || !s->n_attrs || s->n_attrs > NVG_S3_TESS_MAX_ATTRS || s->domain < 1 || s->domain > 2 || !s->control_points ||
        s->control_points > 32 || s->spacing > 2)
        return 0;
    uint32_t locs = 0;
    for (unsigned i = 0; i < s->n_attrs; i++) {
        const struct nvg_s3_tess_attr *a = &s->attr[i];
        if (a->location >= 32 || a->size < 1 || a->size > 4 || a->type > NVG_S3_TWIN_U32 || (a->read >> a->size) ||
            (locs >> a->location & 1))
            return 0;
        locs |= 1u << a->location;
    }
    return 1;
}

static void init(struct ctx *c) {
    memset(c, 0, sizeof *c);
    c->id = 1;
    for (int i = 0; i < S_COUNT; i++) { c->sec[i] = malloc(SECW * sizeof(uint32_t)); if (!c->sec[i]) c->bad = 1; }
}
static void done(struct ctx *c) { for (int i = 0; i < S_COUNT; i++) free(c->sec[i]); }

/* header, decorations, types, then the one function; modes are (mode, operand or ~0u) pairs */
static size_t finish(struct ctx *c, unsigned model, uint32_t main_id, uint32_t label, uint32_t t_void, uint32_t t_fn,
                     int physical, uint32_t glsl, const uint32_t *modes, unsigned nmodes, uint32_t *out, size_t cap) {
    if (c->bad) return 0;
    uint32_t hdr[128]; size_t h = 0, n = 0;
    hdr[h++] = OpCapability | 2u << 16; hdr[h++] = 1;
    if (model) { hdr[h++] = OpCapability | 2u << 16; hdr[h++] = 3; }
    if (physical) { hdr[h++] = OpCapability | 2u << 16; hdr[h++] = 11; hdr[h++] = OpCapability | 2u << 16; hdr[h++] = 5347; }
    if (glsl) {
        hdr[h++] = OpExtInstImport | 6u << 16; hdr[h++] = glsl;
        hdr[h++] = 0x4c534c47; hdr[h++] = 0x6474732e; hdr[h++] = 0x3035342e; hdr[h++] = 0;   /* "GLSL.std.450" */
    }
    hdr[h++] = OpMemoryModel | 3u << 16; hdr[h++] = physical ? 5348 : 0; hdr[h++] = 1;
    if (c->ni > 100) return 0;
    hdr[h++] = OpEntryPoint | (uint32_t)(5 + c->ni) << 16; hdr[h++] = model; hdr[h++] = main_id; hdr[h++] = 0x6e69616d; hdr[h++] = 0;
    for (unsigned i = 0; i < c->ni; i++) hdr[h++] = c->iface[i];
    for (unsigned i = 0; i < nmodes; i++) {
        int op = modes[i * 2 + 1] != ~0u;
        hdr[h++] = OpExecutionMode | (uint32_t)(3 + op) << 16; hdr[h++] = main_id; hdr[h++] = modes[i * 2];
        if (op) hdr[h++] = modes[i * 2 + 1];
    }
    if (h > sizeof hdr / sizeof hdr[0]) return 0;
#define W(v) do { if (n < cap) out[n] = (v); n++; } while (0)
    W(0x07230203); W(0x00010500); W(0); W(c->id); W(0);
    for (size_t i = 0; i < h; i++) W(hdr[i]);
    for (size_t i = 0; i < c->n[S_DEC]; i++) W(c->sec[S_DEC][i]);
    for (size_t i = 0; i < c->n[S_TYPES]; i++) W(c->sec[S_TYPES][i]);
    W(OpFunction | 5u << 16); W(t_void); W(main_id); W(0); W(t_fn);
    W(OpLabel | 2u << 16); W(label);
    for (size_t i = 0; i < c->n[S_BODY]; i++) W(c->sec[S_BODY][i]);
    W(OpFunctionEnd | 1u << 16);
#undef W
    return n;
}
#define DEC(c, ...) INS(c, S_DEC, OpDecorate, __VA_ARGS__)
#define BODY(c, code, ...) INS(c, S_BODY, code, __VA_ARGS__)

size_t nvg_s3_tess_vs_spirv(const struct nvg_s3_tess_spec *s, uint32_t *out, size_t cap) {
    if (!check_spec(s)) return 0;
    struct ctx c; init(&c);
    uint32_t t_void = tid(&c, OpTypeVoid, 0, 0), t_fn = tid(&c, OpTypeFunction, t_void, 0), main_id = NEW(&c), label = NEW(&c);
    for (unsigned i = 0; i < s->n_attrs; i++) {
        const struct nvg_s3_tess_attr *a = &s->attr[i];
        uint32_t t = vec(&c, a->type, a->size), vi = var(&c, SCInput, t, 1), vo = var(&c, SCOutput, t, 1);
        DEC(&c, vi, DecLocation, a->location); DEC(&c, vo, DecLocation, a->location);
        uint32_t v = body1(&c, OpLoad, t, vi);
        BODY(&c, OpStore, vo, v);
    }
    put(&c, S_BODY, 1u << 16 | OpReturn);
    size_t n = c.bad ? 0 : finish(&c, ModVertex, main_id, label, t_void, t_fn, 0, 0, NULL, 0, out, cap);
    done(&c);
    return n;
}

size_t nvg_s3_tess_tcs_spirv(const struct nvg_s3_tess_spec *s, uint32_t *out, size_t cap) {
    if (!check_spec(s)) return 0;
    struct ctx c; init(&c);
    uint32_t t_void = tid(&c, OpTypeVoid, 0, 0), t_fn = tid(&c, OpTypeFunction, t_void, 0), main_id = NEW(&c), label = NEW(&c);
    uint32_t glsl = NEW(&c), t_u32 = U32(&c), t_f32 = F32(&c), t_bool = tid(&c, OpTypeBool, 0, 0);
    uint32_t K0 = KU(&c, 0), K1 = KU(&c, 1);
    const unsigned outer = s->domain == 2 ? 4 : 3, inner = s->domain == 2 ? 1 + 1 : 1, nf = outer + inner;
    /* the control points through */
    uint32_t idv = var(&c, SCInput, t_u32, 1);
    DEC(&c, idv, DecBuiltIn, BiInvocationId);
    uint32_t id = body1(&c, OpLoad, t_u32, idv);
    for (unsigned i = 0; i < s->n_attrs; i++) {
        const struct nvg_s3_tess_attr *a = &s->attr[i];
        uint32_t t = vec(&c, a->type, a->size), arr = tid(&c, OpTypeArray, t, KU(&c, s->control_points));
        uint32_t vi = var(&c, SCInput, arr, 1), vo = var(&c, SCOutput, arr, 1);
        DEC(&c, vi, DecLocation, a->location); DEC(&c, vo, DecLocation, a->location);
        uint32_t pi = body2(&c, OpAccessChain, ptr(&c, SCInput, t), vi, id);
        uint32_t v = body1(&c, OpLoad, t, pi);
        uint32_t po = body2(&c, OpAccessChain, ptr(&c, SCOutput, t), vo, id);
        BODY(&c, OpStore, po, v);
    }
    /* the levels, from invocation 0 */
    uint32_t t_arr4 = tid(&c, OpTypeArray, t_f32, KU(&c, 4)), t_arr2 = tid(&c, OpTypeArray, t_f32, KU(&c, 2));
    uint32_t lo_v = var(&c, SCOutput, t_arr4, 1), li_v = var(&c, SCOutput, t_arr2, 1);
    DEC(&c, lo_v, DecBuiltIn, BiTessLevelOuter); DEC(&c, lo_v, DecPatch);
    DEC(&c, li_v, DecBuiltIn, BiTessLevelInner); DEC(&c, li_v, DecPatch);
    uint32_t pidv = var(&c, SCInput, t_u32, 1);
    DEC(&c, pidv, DecBuiltIn, BiPrimitiveId);
    /* push constants: the scale (word 8) and the factor address (words 10, 11) */
    uint32_t pc = NEW(&c);
    INS(&c, S_TYPES, OpTypeStruct, pc, t_f32, t_u32, t_u32);
    INS(&c, S_DEC, OpDecorate, pc, DecBlock);
    INS(&c, S_DEC, OpMemberDecorate, pc, 0, DecOffset, 4 * NVG_S3_TESS_PUSH_SCALE);
    INS(&c, S_DEC, OpMemberDecorate, pc, 1, DecOffset, 4 * NVG_S3_TESS_PUSH_FACTORS);
    INS(&c, S_DEC, OpMemberDecorate, pc, 2, DecOffset, 4 * NVG_S3_TESS_PUSH_FACTORS + 4);
    uint32_t pcv = var(&c, SCPushConstant, pc, 1);
    /* the factor buffer: a runtime array of words at a device address */
    uint32_t t_ra = tid(&c, OpTypeRuntimeArray, t_u32, 0), fs = NEW(&c);
    INS(&c, S_TYPES, OpTypeStruct, fs, t_ra);
    INS(&c, S_DEC, OpDecorate, t_ra, DecArrayStride, 4);
    INS(&c, S_DEC, OpDecorate, fs, DecBlock);
    INS(&c, S_DEC, OpMemberDecorate, fs, 0, DecOffset, 0);
    uint32_t t_u64 = tid(&c, OpTypeInt, 64, 0), t_uv2 = tid(&c, OpTypeVector, t_u32, 2);
    uint32_t t_v2f = tid(&c, OpTypeVector, t_f32, 2);
    uint32_t cond = body2(&c, OpIEqual, t_bool, id, K0), lthen = NEW(&c), lmerge = NEW(&c);
    BODY(&c, OpSelectionMerge, lmerge, 0);
    BODY(&c, OpBranchConditional, cond, lthen, lmerge);
    BODY(&c, OpLabel, lthen);
    uint32_t pa = body2(&c, OpAccessChain, ptr(&c, SCPushConstant, t_u32), pcv, K1);
    uint32_t lo = body1(&c, OpLoad, t_u32, pa);
    uint32_t pb = body2(&c, OpAccessChain, ptr(&c, SCPushConstant, t_u32), pcv, KU(&c, 2));
    uint32_t hi = body1(&c, OpLoad, t_u32, pb);
    uint32_t uv = NEW(&c); BODY(&c, OpCompositeConstruct, t_uv2, uv, lo, hi);
    uint32_t u64 = body1(&c, OpBitcast, t_u64, uv);
    uint32_t fp = body1(&c, OpConvertUToPtr, ptr(&c, SCPhysical, fs), u64);
    uint32_t sa = body2(&c, OpAccessChain, ptr(&c, SCPushConstant, t_f32), pcv, K0);
    uint32_t scale = body1(&c, OpLoad, t_f32, sa);
    uint32_t base = K0;
    if (s->per_patch) {
        uint32_t prim = body1(&c, OpLoad, t_u32, pidv);
        base = body2(&c, OpIMul, t_u32, prim, KU(&c, nf));
    }
    for (unsigned i = 0; i < nf; i++) {
        uint32_t k = i ? body2(&c, OpIAdd, t_u32, base, KU(&c, i)) : base;
        uint32_t w = body2(&c, OpShiftRightLogical, t_u32, k, K1), lane = body2(&c, OpBitwiseAnd, t_u32, k, K1);
        uint32_t ap = NEW(&c); BODY(&c, OpAccessChain, ptr(&c, SCPhysical, t_u32), ap, fp, K0, w);
        uint32_t wd = NEW(&c); BODY(&c, OpLoad, t_u32, wd, ap, 2, 4);
        uint32_t hv = NEW(&c); BODY(&c, OpExtInst, t_v2f, hv, glsl, 62, wd);   /* UnpackHalf2x16 */
        uint32_t hf = body2(&c, OpVectorExtractDynamic, t_f32, hv, lane);
        uint32_t lv = body2(&c, OpFMul, t_f32, hf, scale);
        if (s->pow2) {   /* exp2(ceil(log2(f))): 0 stays 0 (the patch is culled), as with integer partitioning */
            uint32_t l2 = NEW(&c); BODY(&c, OpExtInst, t_f32, l2, glsl, 30, lv);   /* Log2 */
            uint32_t ce = NEW(&c); BODY(&c, OpExtInst, t_f32, ce, glsl, 9, l2);    /* Ceil */
            uint32_t e2 = NEW(&c); BODY(&c, OpExtInst, t_f32, e2, glsl, 29, ce);   /* Exp2 */
            lv = e2;
        }
        uint32_t dst = body2(&c, OpAccessChain, ptr(&c, SCOutput, t_f32), i < outer ? lo_v : li_v, KU(&c, i < outer ? i : i - outer));
        BODY(&c, OpStore, dst, lv);
    }
    BODY(&c, OpBranch, lmerge);
    BODY(&c, OpLabel, lmerge);
    put(&c, S_BODY, 1u << 16 | OpReturn);
    const uint32_t modes[] = { 26, s->control_points };
    size_t n = c.bad ? 0 : finish(&c, ModControl, main_id, label, t_void, t_fn, 1, glsl, modes, 1, out, cap);
    done(&c);
    return n;
}

size_t nvg_s3_tess_twin_spirv(const struct nvg_s3_tess_spec *s, const struct nvg_s3_twin_spec *f, uint32_t *out, size_t cap) {
    if (!check_spec(s) || !f || f->n_inputs > NVG_S3_TWIN_MAX_INPUTS) return 0;
    struct ctx c; init(&c);
    uint32_t t_void = tid(&c, OpTypeVoid, 0, 0), t_fn = tid(&c, OpTypeFunction, t_void, 0), main_id = NEW(&c), label = NEW(&c);
    uint32_t t_u32 = U32(&c), t_f32 = F32(&c), acc = KU(&c, 0);
    /* every read goes into one xor, as the fragment twin does */
    for (unsigned i = 0; i < s->n_attrs; i++) {
        const struct nvg_s3_tess_attr *a = &s->attr[i];
        if (!a->read) continue;
        uint32_t t = vec(&c, a->type, a->size), arr = tid(&c, OpTypeArray, t, KU(&c, s->control_points));
        uint32_t vi = var(&c, SCInput, arr, 1);
        DEC(&c, vi, DecLocation, a->location);
        for (unsigned j = 0; j < s->control_points; j++) {
            uint32_t p = body2(&c, OpAccessChain, ptr(&c, SCInput, t), vi, KU(&c, j));
            uint32_t v = body1(&c, OpLoad, t, p);
            for (unsigned k = 0; k < a->size; k++) {
                if (!(a->read >> k & 1)) continue;
                uint32_t x = v;
                if (a->size > 1) { x = NEW(&c); BODY(&c, OpCompositeExtract, scalar(&c, a->type), x, v, k); }
                uint32_t b = x;
                if (a->type != NVG_S3_TWIN_U32) b = body1(&c, OpBitcast, t_u32, x);
                acc = body2(&c, OpBitwiseXor, t_u32, acc, b);
            }
        }
    }
    uint32_t t_v3 = tid(&c, OpTypeVector, t_f32, 3), tc = var(&c, SCInput, t_v3, 1);
    DEC(&c, tc, DecBuiltIn, BiTessCoord);
    uint32_t tcv = body1(&c, OpLoad, t_v3, tc), tcx = NEW(&c);
    BODY(&c, OpCompositeExtract, t_f32, tcx, tcv, 0);
    uint32_t b = body1(&c, OpBitcast, t_u32, tcx);
    acc = body2(&c, OpBitwiseXor, t_u32, acc, b);
    (void)t_u32;
    /* the outputs: the position and each fragment input, every component the folded value */
    uint32_t t_v4 = vec(&c, NVG_S3_TWIN_F32, 4), pos = var(&c, SCOutput, t_v4, 1);
    DEC(&c, pos, DecBuiltIn, BiPosition);
    uint32_t fv = body1(&c, OpBitcast, t_f32, acc), pv = NEW(&c);
    BODY(&c, OpCompositeConstruct, t_v4, pv, fv, fv, fv, fv);
    BODY(&c, OpStore, pos, pv);
    for (unsigned i = 0; i < f->n_inputs; i++) {
        const struct nvg_s3_twin_input *in = &f->in[i];
        if (in->location >= 32 || in->size < 1 || in->size > 4 || in->type > NVG_S3_TWIN_U32) { done(&c); return 0; }
        uint32_t t = vec(&c, in->type, in->size), ov = var(&c, SCOutput, t, 1);
        DEC(&c, ov, DecLocation, in->location);
        if (in->interp == NVG_S3_TWIN_FLAT || in->type != NVG_S3_TWIN_F32) DEC(&c, ov, DecFlat);
        uint32_t x = in->type == NVG_S3_TWIN_U32 ? acc : body1(&c, OpBitcast, scalar(&c, in->type), acc);
        if (in->size > 1) {
            uint32_t v = NEW(&c);
            put(&c, S_BODY, (uint32_t)(3 + in->size) << 16 | OpCompositeConstruct); put(&c, S_BODY, t); put(&c, S_BODY, v);
            for (unsigned k = 0; k < in->size; k++) put(&c, S_BODY, x);
            x = v;
        }
        BODY(&c, OpStore, ov, x);
    }
    put(&c, S_BODY, 1u << 16 | OpReturn);
    uint32_t modes[8]; unsigned nm = 0;
    modes[nm * 2] = s->domain == 2 ? 24 : 22; modes[nm++ * 2 + 1] = ~0u;
    modes[nm * 2] = s->spacing == 0 ? 1 : s->spacing == 1 ? 3 : 2; modes[nm++ * 2 + 1] = ~0u;
    modes[nm * 2] = s->ccw ? 5 : 4; modes[nm++ * 2 + 1] = ~0u;
    if (s->point_mode) { modes[nm * 2] = 10; modes[nm++ * 2 + 1] = ~0u; }
    size_t n = c.bad ? 0 : finish(&c, ModEval, main_id, label, t_void, t_fn, 0, 0, modes, nm, out, cap);
    done(&c);
    return n;
}
