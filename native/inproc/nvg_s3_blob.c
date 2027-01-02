/* SPDX-License-Identifier: GPL-3.0-only
 * S3 pipeline binary builder for NVIDIA's proprietary ICD 620.70.06: see nvg_s3_blob.h. Host-testable C, no GPU. */
#include "nvg_s3_blob.h"
#include "nvg_s3_opclass.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint32_t rd32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static uint16_t rd16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }
static uint64_t rd64(const uint8_t *p) { return (uint64_t)rd32(p) | (uint64_t)rd32(p + 4) << 32; }
static void wr32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); }
static void wr64(uint8_t *p, uint64_t v) { wr32(p, (uint32_t)v); wr32(p + 4, (uint32_t)(v >> 32)); }

#define UC_SECTIONS 0x20u
#define UC_REC 0x20u
#define UC_STAGE 0x10u     /* u16: NVG_S3_STAGE_* (pb12: 1 vertex, 2 fragment; pb2-pb8: 5 compute; pb31: 9 mesh) */
/* +0x12 (u16) is the card's generation, not a format: NVIDIA's compiler (620.85.02, CPU harness) writes 1 for Turing, 2 for
 * Ampere, 5 for Ada and 4 for Blackwell with the same sections and records. It is not checked: until 1-ene only 4 passed,
 * so every pipeline of a Turing, Ampere or Ada card was refused. */

/* section kinds the exports carried, per stage. Compute (pb2-pb8: pb.comp, inj.comp, air2nvvm's inj, s1-s4): 1, 3, 33,
 * 57, 69, and 24 with threadgroup memory (pb9 u3/u5/u2 ran with it). Vertex and fragment (pb12 g.vert/g.frag, rebuilt
 * and run in pb13): 53 in both, 54/55/58/83 in the vertex shader, 44 in the fragment shader, 45 in both. Mesh (pb31
 * mt, mt2): 0x4004b, 45, 53, 54, 55, 58, 83, and 23 in mt2 (threadgroup_position_in_grid); their fragments as pb12's.
 * 77 (128 bytes) in a mesh stage with per-primitive outputs: the driver's own (pb35 cprim, gmp.mesh) and air2nvvm's
 * meshPrim (pb36 dprim/eprim, drawn 4096/4096 from the exported binary alone) both carry it. */
/* 21 (0x15): local memory, its size in the record (STL/LDL: WindowServer's blurs and window shadows). pb45's exports
 * of a fragment (1056 and 160 bytes), a vertex and a kernel with local memory carry it, and their state blocks are
 * those of the same stages without it (graphics: none; the kernel: its push and global words), so the size lives in
 * the NVuc alone. */
static int kind_known(uint32_t stage, uint32_t k) {
    if (k == 1 || k == 3 || k == 33 || k == 57 || k == 69) return 1;
    /* 0x1204 (no data, aux 1: a call into libdevice's division): in the kernels below on an RTX 50, and in ordinary ones on
     * an RTX 20 to 40, whose compiler calls where the RTX 50's inlines. Any stage may call; no driver export of a graphics one. */
    if (k == 0x1204u) return 1;
    if (k == 21 && (stage == NVG_S3_STAGE_COMPUTE || stage == NVG_S3_STAGE_VERTEX || stage == NVG_S3_STAGE_FRAGMENT)) return 1;
    switch (stage) {
    /* 16 and 0x1210 in compute: by analogy with the fragment stage's jump table below, NOT measured on a driver export of
     * a kernel (the sections are the compiler's own c[0x1] data and relocations; the state words describe resources).
     * 178 of Apple's 3370 kernels carry them (sweep of 2026-12-10) and without them their pipelines do not exist. */
    /* 23 55 58 83 in compute: K1 2026-12-11 int64_math (MetalTest) refused a kernel whose NVuc carried 3 1 69 23 55 83 58 57 33
     * (k1-results/metaltest-20261211-173731/nuvc, 909-0): nvdisasm 13.5.37 shows the code calls three subroutines with
     * CALL.REL/RET.REL (the 64-bit division and remainder of libdevice, I2F.U64.RP ... F2I.U64), the same kinds as the vertex
     * and mesh stages' calls (pb43 v_quad). The state words are those of the resources alone; the driver's own export of such a
     * compute (pb49) will compare them, tools/k1_oracles.sh */
    /* 60 in compute: shared memory the NVuc declares itself, its size in word 5 of the record (CoreImage's lanczosDownH/V
     * through the stitcher, K1 14-dic: 40 and 48 KiB, no section 24). pb52 (layout_oracle shared, 0.5-96 KiB): the driver's
     * exports carry the size in the launch word 0x44 alone; nvg_s3_pipeline.c adds it to the declared bytes there
     * (nvg_s3_shared_total).
     * Accepted without the raise, the kernels ran and wrote nothing; with it they match the software renderer. */
    /* 0x1204 in compute: a record with no data (aux 1) in the kernels that call libdevice's 64-bit division
     * (__cuda_sm20_div_u64), PolyStrata's poly_mul_q4_0..q8_0 (22-dic) */
    case NVG_S3_STAGE_COMPUTE: return k == 24 || k == 16 || k == 0x1210u || k == 0x1204u || k == 23 || k == 55 || k == 58 || k == 83 || k == 60;
    /* 23 in a vertex stage: pb43 v_quad (BSSY/BSYNC around gl_InstanceIndex branches), whose state words were those of
     * the instance index alone (nvg_s3_state_graphics_mem) */
    /* 78 (no data, aux 0xffff0000) in a vertex stage that instances the views of a multiview pass in the shader
     * (multiviewInShaderViewInstancing): the driver's own export of oracle omv (k1-results/vissum-20261215/omv, 013-0),
     * whose state words are otab's */
    /* 16 and 0x1210 in a vertex or tessellation stage: the fragment stage's jump table below, which RTX 20 to 40 compilers
     * emit in a vertex function of rsqrt, rint or round (test_generaciones.sh, ws_ops.py); NOT measured on a driver export
     * of a vertex stage, taken by analogy as the compute stage's. Section 16 alone is also the 64-bit
     * addends of IMAD.WIDE in c[0x1] (macOS 27.3.1's QuartzCore stroke_*_vert on cc 7.5 to 8.9: 8, 16, 32) */
    case NVG_S3_STAGE_VERTEX: return k == 23 || k == 45 || k == 53 || k == 54 || k == 55 || k == 58 || k == 83 || k == 78 ||
                                     k == 16 || k == 0x1210u;
    /* pb48: the kinds of the vertex stage's export (45 53 54 55 58 83) in both tessellation stages */
    case NVG_S3_STAGE_TESS_CONTROL: case NVG_S3_STAGE_TESS_EVAL: return k == 45 || k == 53 || k == 54 || k == 55 || k == 58 || k == 83 ||
                                                                      k == 16 || k == 0x1210u;
    /* 16 and 0x1210 in a fragment stage: a BRX jump table in c[0x1] and its relocations (a switch NVIDIA's compiler
     * lowered to an indirect branch). pb46 (K1 24H241, layout_oracle switch): the driver's own export of such a
     * fragment carries both sections and the state nvg_s3_state_graphics builds, no word changed (s3_states.py: none) */
    /* 23 in a fragment stage: the driver's own export of a fragment under the pixel interlock (oracle ofsi, 010-4: its
     * ticket loop's BSSY/BSYNC; also 55, 58 and 83, as the vertex stage's), whose state nvg_s3_state_fragment_interlock builds */
    case NVG_S3_STAGE_FRAGMENT: return k == 16 || k == 0x1210u || k == 44 || k == 45 || k == 53 || k == 23 || k == 55 || k == 58 || k == 83;
    /* 0x4b in a mesh stage carries the threads per mesh threadgroup in its high half (pb41m omesh: 0x4004b at 4 threads,
     * NVGMetal's probe mesh-resources: 0x20004b at 32; omesh32 exports the state at 32) */
    case NVG_S3_STAGE_MESH: return (k & 0xffffu) == 0x4bu || k == 23 || k == 45 || k == 53 || k == 54 || k == 55 || k == 58 || k == 77 ||
                                   k == 83;
    /* pb35 ctask's export: the mesh kinds with 0x2004c in place of 0x4004b; as 0x4b in a mesh stage, the high half is the
     * threads per object threadgroup (ctask: 2; NVGMetal's probe mesh-object: 4, K1 tanda 15-dic 0x4004c) */
    case NVG_S3_STAGE_TASK: return (k & 0xffffu) == 0x4cu || k == 23 || k == 45 || k == 53 || k == 54 || k == 55 || k == 58 || k == 83;
    default: return 0;
    }
}

/* a record with no data, no size and no word set states nothing but its kind: the driver's to read, never a reason to refuse */
static int record_empty(const uint8_t *r) {
    for (uint32_t o = 4; o < UC_REC; o++) if (r[o]) return 0;
    return 1;
}
/* 0x3e (62) in a fragment stage before the RTX 50: the colour a fragment that writes constants alone returns, inline in
 * the record's four words, no data (a fragment of float4(0, 1, 0, 1): 0 3f800000 0 3f800000; WindowServer's fixed_frag
 * of zeros: an empty record). The RTX 50's compiler leaves it out; the driver reads it from the NVuc as it does on Linux */
static int record_constant_colour(uint32_t stage, const uint8_t *r) {
    return stage == NVG_S3_STAGE_FRAGMENT && rd32(r) == 62u && rd32(r + 4) == 0 && !rd32(r + 8) && !rd32(r + 12);
}
static int record_known(uint32_t stage, const uint8_t *r) {
    return record_empty(r) || record_constant_colour(stage, r) || kind_known(stage, rd32(r));
}

static int uc_check(const uint8_t *uc, size_t len, uint32_t *n, uint32_t *total, uint64_t *base) {
    if (len < UC_SECTIONS || memcmp(uc, "NVuc", 4) || rd32(uc + 4) != 1) return NVG_S3_BAD_NVUC;
    *n = rd16(uc + 8);
    *total = rd32(uc + 0x18);
    uint64_t hdr = UC_SECTIONS + (uint64_t)UC_REC * *n;
    if (*total > len || hdr > *total) return NVG_S3_BAD_NVUC;
    /* the NVuc as the compiler returns it holds absolute addresses of its own sections, the first right after the
     * records (nvuc.py parse); a normalized one holds offsets, so base is 0 */
    uint64_t lo = UINT64_MAX;
    for (uint32_t i = 0; i < *n; i++) { uint64_t p = rd64(uc + UC_SECTIONS + UC_REC * i + 8); if (p && p < lo) lo = p; }
    *base = lo == UINT64_MAX ? 0 : lo - hdr;
    for (uint32_t i = 0; i < *n; i++) {
        const uint8_t *r = uc + UC_SECTIONS + UC_REC * i;
        uint64_t p = rd64(r + 8), sz = rd32(r + 4);
        if (p && (p - *base < hdr || p - *base + sz > *total)) return NVG_S3_BAD_NVUC;
    }
    return NVG_S3_OK;
}

int nvg_s3_nvuc_normalize(uint8_t *uc, size_t len, size_t *size) {
    uint32_t n, total; uint64_t base;
    int rc = uc_check(uc, len, &n, &total, &base);
    if (rc) return rc;
    for (uint32_t i = 0; i < n; i++) {
        uint8_t *r = uc + UC_SECTIONS + UC_REC * i;
        uint64_t p = rd64(r + 8);
        if (p) wr64(r + 8, p - base);
    }
    *size = total;
    return NVG_S3_OK;
}

void nvg_s3_state_compute(uint8_t st[NVG_S3_STATE_SIZE], uint32_t x, uint32_t y, uint32_t z) {
    /* the words every compute export shows (pb2 x1/x6 and pb3 exports): 0x34 = 0x10000; four runs of 0xffffffff
     * (0x7c-0xf8, 0x108-0x184, 0x194-0x210, 0x220-0x29c); 0x2d4 = 4, 0x2dc = 2, 0x2e4 = 1, 0x2e8 = 1. The hash at
     * 0x2a8 is not checked (pb4) and stays zero; so do the tail words (no GLVC tail, pb5 y2). */
    static const struct { uint16_t lo, hi; } ff[] = { { 0x7c, 0xf8 }, { 0x108, 0x184 }, { 0x194, 0x210 }, { 0x220, 0x29c } };
    memset(st, 0, NVG_S3_STATE_SIZE);
    wr32(st + 0x34, 0x10000);
    for (size_t i = 0; i < sizeof ff / sizeof ff[0]; i++)
        for (uint32_t o = ff[i].lo; o <= ff[i].hi; o += 4) wr32(st + o, 0xffffffffu);
    wr32(st + 0x2d4, 4); wr32(st + 0x2dc, 2); wr32(st + 0x2e4, 1); wr32(st + 0x2e8, 1);
    wr32(st + NVG_S3_STATE_LOCAL, x); wr32(st + NVG_S3_STATE_LOCAL + 4, y); wr32(st + NVG_S3_STATE_LOCAL + 8, z);
}

void nvg_s3_state_compute_table(uint8_t st[NVG_S3_STATE_SIZE], uint32_t x, uint32_t y, uint32_t z, uint32_t tg, int reads_table) {
    /* pb40c: the driver's nvgl / nvgls / donor exports of the table layout, hash and tail words zeroed (nvg_s3_blob.h) */
    nvg_s3_state_compute(st, x, y, z);
    wr32(st + 0x34, 0); wr32(st + 0x50, 0x100);
    if (reads_table) { wr32(st + 0x30, 1); wr32(st + 0x64, 2); wr32(st + 0x68, 3); wr32(st + 0x2dc, 5); }
    wr32(st + NVG_S3_STATE_THREADGROUP, tg);
    if (tg) { wr32(st + 0x54, 0x1000000); wr32(st + 0x58, 0x100); }
}

void nvg_s3_state_compute_used(uint8_t st[NVG_S3_STATE_SIZE], uint32_t x, uint32_t y, uint32_t z, uint32_t tg,
                               const struct nvg_s3_use *u) {
    /* pb40c, pb41, pb42: nvg_s3_blob.h */
    nvg_s3_state_compute(st, x, y, z);
    wr32(st + 0x30, (u->table ? 1u : 0u) | (u->bank3 ? 2u : 0u) | (u->bank4 ? 4u : 0u));
    wr32(st + 0x34, u->bank0 ? 0x10000u : 0u);
    wr32(st + 0x50, 0x100);
    if (u->bank0_16) { wr32(st + 0x64, 2); wr32(st + 0x68, u->bank0_16); }
    wr32(st + 0x2dc, u->global ? 5u : 2u);
    wr32(st + NVG_S3_STATE_THREADGROUP, tg);
    if (tg) { wr32(st + 0x54, 0x1000000); wr32(st + 0x58, 0x100); }
}

void nvg_s3_state_graphics_used(uint8_t st[NVG_S3_STATE_SIZE], int global, int fragment_surface_store) {
    nvg_s3_state_graphics(st);
    if (global) wr32(st + 0x2dc, 5);
    if (fragment_surface_store) wr32(st + 0x5c, 1);
}

void nvg_s3_state_graphics_mem(uint8_t st[NVG_S3_STATE_SIZE], int fragment, const struct nvg_s3_mem *m) {
    /* a fragment that stores to device memory: +0x05c = 1 as for a storage-texture store, and +0x2dc = 5 even with no
     * device load (pb41 ofst / ofsts / ofsib, K1 19-dic k1-results/ofst-20261219: the driver's own exports). Any stage
     * that stores to device memory takes +0x2dc = 5 with no device load too; a storage-texture store alone outside the
     * fragment and a fragment that only reads storage textures add no word (pb41 ovso, ovsso, omso, omsso, otso, otsso,
     * ofsld, omfsld, K1 20-dic k1-results/m43-20261220) */
    const int fstore = fragment && m->global_store;
    nvg_s3_state_graphics_used(st, m->global_load || m->global_store, fragment && (m->surface_store || fstore));
    if (!fragment && m->instance_id) wr32(st + 0x000, 0x10000);
    if (fragment && m->flat_input) wr32(st + 0x028, 1);
}

int nvg_s3_nvuc_memory(const uint8_t *uc, size_t len, struct nvg_s3_mem *m) {
    uint32_t n, total; uint64_t base;
    memset(m, 0, sizeof *m);
    int rc = uc_check(uc, len, &n, &total, &base);
    if (rc) return rc;
    for (uint32_t i = 0; i < n; i++) {
        const uint8_t *r = uc + UC_SECTIONS + UC_REC * i;
        uint64_t p = rd64(r + 8), sz = rd32(r + 4);
        if (rd32(r) != 1 || !p) continue;   /* kind 1: the code, 16-byte instructions */
        const uint8_t *c = uc + (p - base);
        for (uint64_t at = 0; at + 16 <= sz; at += 16) {
            uint32_t op = rd32(c + at) & 0xfffu;
            /* ALD (0x321) with no index register (RZ in bits 24-31) and attribute a[0x2f8]: the instance index;
             * IPA (0x326) with mode 4 in bits 12-15 of its third word: IPA.CONSTANT (pb43, nvdisasm) */
            if (op == 0x321u && (rd32(c + at) >> 24) == 0xffu && ((rd32(c + at + 4) >> 8) & 0xffffu) == 0x2f8u) m->instance_id = 1;
            if (op == 0x326u && ((rd32(c + at + 8) >> 12) & 0xfu) == 4u) m->flat_input = 1;
            size_t lo = 0, hi = sizeof nvg_s3_opclass / sizeof nvg_s3_opclass[0];
            while (lo < hi) { size_t mid = (lo + hi) / 2; if (nvg_s3_opclass[mid].op < op) lo = mid + 1; else hi = mid; }
            if (lo == sizeof nvg_s3_opclass / sizeof nvg_s3_opclass[0] || nvg_s3_opclass[lo].op != op) {
                /* an opcode no disassembled NVuc has shown: taken as touching memory (a global load: +0x2dc = 5, the
                 * state every stage the GPU has run with a table takes), not refused; the first one is kept for the log */
                if (!m->unknown_op) {
                    m->unknown_op = op;
                    for (unsigned w = 0; w < 4; w++) m->unknown_words[w] = rd32(c + at + 4*w);
                }
                m->global_load = 1;
                continue;
            }
            switch (nvg_s3_opclass[lo].cls) {
            case 1: m->global_load = 1; break;
            case 2: m->global_store = 1; if (op != 0x3a8u && op != 0x9a8u && op != 0x98eu) m->store_not_ticket = 1; break;   /* the ticket: ATOMG (CPU oracle), REDG.E.ADD 0x98e (the driver on the GPU: oracle ofsi) */
            case 3: m->surface_load = 1; break;
            case 4: m->surface_store = 1; break;
            case 5: m->generic = 1; if (op == 0x385u || op == 0x985u || op == 0x38au || op == 0x38bu || op == 0x98au) m->generic_store = 1; break;   /* ST, and ATOM */
            default: break;
            }
        }
    }
    return NVG_S3_OK;
}

void nvg_s3_state_fragment_interlock(uint8_t st[NVG_S3_STATE_SIZE]) { wr32(st + 0x018, 1); }

void nvg_s3_state_tess_control(uint8_t st[NVG_S3_STATE_SIZE], int global) {
    nvg_s3_state_graphics_used(st, global, 0);
    wr32(st + 0x004, 4); wr32(st + 0x008, 0x202); wr32(st + 0x00c, 0x901);
}

int nvg_s3_state_tess_eval(uint8_t st[NVG_S3_STATE_SIZE], const struct nvg_s3_tess *t, int global) {
    static const uint32_t domain[3] = { 4, 7, 0x8e7a }, spacing[3] = { 0x202, 0x8e7b, 0x8e7c };
    nvg_s3_state_graphics_used(st, global, 0);
    if (t->domain < 0 || t->domain > 2 || t->spacing < 0 || t->spacing > 2) return -1;
    wr32(st + 0x004, domain[t->domain]); wr32(st + 0x008, spacing[t->spacing]); wr32(st + 0x00c, t->ccw ? 0x901 : 0x900);
    if (t->point_mode) wr32(st + 0x010, 1);
    /* global 2: an evaluation that loads from and stores to device memory exports +0x2dc = 8 (pb50 tq_rst; a store alone,
     * tq_st, and a load alone, tq_r, export 5; storage-texture loads and stores, tq_ss and tq_sl, nothing: K1 20-dic
     * k1-results/m43t-20261220) */
    if (global == 2) wr32(st + 0x2dc, 8);
    return 0;
}

void nvg_s3_state_graphics(uint8_t st[NVG_S3_STATE_SIZE]) {
    /* pb12's vertex and fragment exports: the compute state with 0x34 and the launch words (0x38-0x44) zero */
    nvg_s3_state_compute(st, 0, 0, 0);
    wr32(st + 0x34, 0);
}

int nvg_s3_nvuc_unknown_kind(const uint8_t *uc, size_t len, uint32_t *kind) {
    uint32_t n, total; uint64_t base;
    int stage = nvg_s3_nvuc_stage(uc, len);
    if (stage < 0 || uc_check(uc, len, &n, &total, &base)) return 0;
    for (uint32_t i = 0; i < n; i++) {
        const uint8_t *r = uc + UC_SECTIONS + UC_REC * i;
        if (!record_known((uint32_t)stage, r)) { *kind = rd32(r); return 1; }
    }
    return 0;
}

uint32_t nvg_s3_nvuc_shared_bytes(const uint8_t *uc, size_t len) {
    uint32_t n, total, m = 0; uint64_t base;
    if (nvg_s3_nvuc_stage(uc, len) != NVG_S3_STAGE_COMPUTE || uc_check(uc, len, &n, &total, &base)) return 0;
    for (uint32_t i = 0; i < n; i++) {
        const uint8_t *r = uc + UC_SECTIONS + UC_REC * i;
        if (rd32(r) == 60 && rd32(r + 20) > m) m = rd32(r + 20);
    }
    return m;
}

uint32_t nvg_s3_shared_total(uint32_t declared, uint32_t section60) {
    return section60 ? ((declared + 127u) & ~127u) + section60 : declared;
}

void nvg_s3_nvuc_describe(const uint8_t *uc, size_t len, char *out, size_t n) {
    uint32_t cnt, total; uint64_t base;
    size_t o = 0;
    if (!out || !n) return;
    out[0] = 0;
    int stage = nvg_s3_nvuc_stage(uc, len);
    if (stage < 0 || uc_check(uc, len, &cnt, &total, &base)) return;
    o += (size_t)snprintf(out + o, n - o, "stage %d, sections", stage);
    int shown = 0;
    for (uint32_t i = 0; i < cnt && o < n; i++) {
        uint32_t k = rd32(uc + UC_SECTIONS + UC_REC * i);
        o += (size_t)snprintf(out + o, n - o, " %u(%u)", k, rd32(uc + UC_SECTIONS + UC_REC * i + 4));
        if (!shown && !kind_known((uint32_t)stage, k) && o < n) {
            o += (size_t)snprintf(out + o, n - o, "; first unknown record");
            for (int b = 0; b < (int)UC_REC && o < n; b += 4)
                o += (size_t)snprintf(out + o, n - o, " %08x", rd32(uc + UC_SECTIONS + UC_REC * i + b));
            shown = 1;
        }
    }
    if (o >= n) out[n - 1] = 0;
}

int nvg_s3_nvuc_stage(const uint8_t *uc, size_t len) {
    uint32_t n, total; uint64_t base;
    if (uc_check(uc, len, &n, &total, &base) ) return -1;
    uint32_t s = rd16(uc + UC_STAGE);
    return s == NVG_S3_STAGE_VERTEX || s == NVG_S3_STAGE_FRAGMENT || s == NVG_S3_STAGE_COMPUTE || s == NVG_S3_STAGE_MESH ||
           s == NVG_S3_STAGE_TASK || s == NVG_S3_STAGE_TESS_CONTROL || s == NVG_S3_STAGE_TESS_EVAL ? (int)s : -1;
}

/* zstd frame (RFC 8878) with a 4-byte content size, single segment, no checksum, raw blocks of at most 128 KiB */
#define ZMAGIC 0xfd2fb528u
#define ZBLOCK (128u * 1024u)
static size_t frame_size(size_t n) { return 4 + 1 + 4 + 3 * (n ? (n + ZBLOCK - 1) / ZBLOCK : 1) + n; }

const uint8_t *nvg_s3_blob_inner(const uint8_t *b, size_t len, uint8_t *scratch, size_t cap, size_t *n) {
    if (len < 13 || rd32(b + 4) != ZMAGIC || b[8] != 0xa0) return NULL;
    uint32_t want = rd32(b), fcs = rd32(b + 9);
    if (want != fcs || want > cap) return NULL;
    size_t at = 13, got = 0;
    for (;;) {
        if (at + 3 > len) return NULL;
        uint32_t h = (uint32_t)b[at] | (uint32_t)b[at + 1] << 8 | (uint32_t)b[at + 2] << 16;
        uint32_t sz = h >> 3;
        at += 3;
        if (((h >> 1) & 3) != 0 || at + sz > len || got + sz > want) return NULL;   /* raw blocks only */
        memcpy(scratch + got, b + at, sz);
        at += sz; got += sz;
        if (h & 1) break;
    }
    if (got != want || at != len) return NULL;
    *n = got;
    return scratch;
}

int nvg_s3_state_from_blob(const uint8_t *blob, size_t len, uint8_t state[NVG_S3_STATE_SIZE]) {
    enum { SCRATCH = 1u << 20 };
    uint8_t *scratch = malloc(SCRATCH);   /* per call, not static: callers on several threads (PA3) */
    if (!scratch) return NVG_S3_BAD_TEMPLATE;
    size_t n;
    int r = NVG_S3_BAD_TEMPLATE;
    const uint8_t *in = nvg_s3_blob_inner(blob, len, scratch, SCRATCH, &n);
    if (in && n >= 8 + UC_SECTIONS && !memcmp(in, NVG_S3_MAGIC, 8)) {
        uint32_t total = rd32(in + 8 + 0x18);
        if (8 + (size_t)total + NVG_S3_STATE_SIZE <= n) { memcpy(state, in + 8 + total, NVG_S3_STATE_SIZE); r = NVG_S3_OK; }
    }
    free(scratch);
    return r;
}

int nvg_s3_blob_pack(const uint8_t *uc, size_t uc_len, const uint8_t st[NVG_S3_STATE_SIZE], unsigned flags,
                     uint8_t *out, size_t *out_size) {
    uint32_t n, total; uint64_t base;
    int rc = uc_check(uc, uc_len, &n, &total, &base);
    if (rc) return rc;
    int stage = nvg_s3_nvuc_stage(uc, uc_len);
    if (stage < 0) return NVG_S3_UNSUPPORTED;
    for (uint32_t i = 0; i < n && !(flags & NVG_S3_ANY_KIND); i++)
        if (!record_known((uint32_t)stage, uc + UC_SECTIONS + UC_REC * i)) return NVG_S3_UNSUPPORTED;
    size_t inner = 8 + (size_t)total + NVG_S3_STATE_SIZE + NVG_S3_PAD, need = 4 + frame_size(inner);
    if (!out || *out_size < need) { *out_size = need; return NVG_S3_NO_SPACE; }
    /* frame header */
    wr32(out, (uint32_t)inner);
    wr32(out + 4, ZMAGIC);
    out[8] = 0xa0;                     /* FCS field 4 bytes, single segment */
    wr32(out + 9, (uint32_t)inner);
    size_t at = 13, done = 0;
    while (done < inner) {
        size_t sz = inner - done < ZBLOCK ? inner - done : ZBLOCK;
        int last = done + sz == inner;
        uint32_t h = (uint32_t)sz << 3 | (last ? 1u : 0u);
        out[at] = (uint8_t)h; out[at + 1] = (uint8_t)(h >> 8); out[at + 2] = (uint8_t)(h >> 16);
        at += 3;
        for (size_t k = 0; k < sz; k++) {
            size_t i = done + k;
            uint8_t v;
            if (i < 8) v = (uint8_t)NVG_S3_MAGIC[i];
            else if (i < 8 + total) {
                size_t u = i - 8;
                v = uc[u];
                /* section pointers (bytes 8..15 of each record) as offsets */
                if (u >= UC_SECTIONS && u < UC_SECTIONS + (size_t)UC_REC * n && ((u - UC_SECTIONS) % UC_REC) / 8 == 1) {
                    size_t r = UC_SECTIONS + (u - UC_SECTIONS) / UC_REC * UC_REC;
                    uint64_t p = rd64(uc + r + 8);
                    if (p) p -= base;
                    v = (uint8_t)(p >> 8 * ((u - r - 8) & 7));
                }
            } else if (i < 8 + total + NVG_S3_STATE_SIZE) v = st[i - 8 - total];
            else v = 0;                    /* NVG_S3_PAD */
            out[at + k] = v;
        }
        at += sz; done += sz;
    }
    *out_size = at;
    return NVG_S3_OK;
}

int nvg_s3_blob_build(const uint8_t *uc, size_t uc_len, const uint8_t *state, uint32_t x, uint32_t y, uint32_t z,
                      uint32_t threadgroup_bytes, uint8_t *out, size_t *out_size) {
    uint8_t st[NVG_S3_STATE_SIZE];
    if (nvg_s3_nvuc_stage(uc, uc_len) != NVG_S3_STAGE_COMPUTE) return NVG_S3_UNSUPPORTED;
    if (state) memcpy(st, state, NVG_S3_STATE_SIZE); else nvg_s3_state_compute(st, x, y, z);
    if (!state) wr32(st + NVG_S3_STATE_THREADGROUP, threadgroup_bytes);
    wr32(st + NVG_S3_STATE_LOCAL, x); wr32(st + NVG_S3_STATE_LOCAL + 4, y); wr32(st + NVG_S3_STATE_LOCAL + 8, z);
    wr32(st + 0x2d0, 0); wr32(st + 0x2d8, 0); wr32(st + 0x2e0, 0);
    return nvg_s3_blob_pack(uc, uc_len, st, 0, out, out_size);
}

int nvg_s3_blob_build_graphics(const uint8_t *uc, size_t uc_len, uint8_t *out, size_t *out_size) {
    return nvg_s3_blob_build_graphics_state(uc, uc_len, NULL, out, out_size);
}

int nvg_s3_blob_build_graphics_state(const uint8_t *uc, size_t uc_len, const uint8_t *state, uint8_t *out, size_t *out_size) {
    int stage = nvg_s3_nvuc_stage(uc, uc_len);
    if (stage != NVG_S3_STAGE_VERTEX && stage != NVG_S3_STAGE_FRAGMENT && stage != NVG_S3_STAGE_MESH && stage != NVG_S3_STAGE_TASK &&
        stage != NVG_S3_STAGE_TESS_CONTROL && stage != NVG_S3_STAGE_TESS_EVAL) return stage < 0 ? NVG_S3_BAD_NVUC : NVG_S3_UNSUPPORTED;
    uint8_t st[NVG_S3_STATE_SIZE];
    if (state) memcpy(st, state, NVG_S3_STATE_SIZE); else nvg_s3_state_graphics(st);
    return nvg_s3_blob_pack(uc, uc_len, st, 0, out, out_size);
}

uint32_t nvg_s3_key_slot(int stage) {
    /* pb12: vertex 0, fragment 1; compute 5; pb31: mesh 7 (and its pipeline's fragment 1); pb35 ctask: task 6; pb48: tessellation control 3, evaluation 4 */
    switch (stage) {
    case NVG_S3_STAGE_VERTEX: return 0;
    case NVG_S3_STAGE_FRAGMENT: return 1;
    case NVG_S3_STAGE_COMPUTE: return 5;
    case NVG_S3_STAGE_MESH: return 7;
    case NVG_S3_STAGE_TASK: return 6;
    case NVG_S3_STAGE_TESS_CONTROL: return 3;   /* pb48 */
    case NVG_S3_STAGE_TESS_EVAL: return 4;
    default: return 0xffffffffu;
    }
}

void nvg_s3_key(const uint8_t identity[32], int stage, uint8_t key[NVG_S3_KEY_SIZE]) {
    memcpy(key, identity, 16);
    wr32(key + 16, nvg_s3_key_slot(stage));
}
