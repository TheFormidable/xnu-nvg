/* SPDX-License-Identifier: GPL-3.0-only
 *
 * S3 (design metal/docs/03 §5): a VK_KHR_pipeline_binary blob for NVIDIA's proprietary ICD 620.70.06, built from an
 * NVuc that NVIDIA's own compiler (GLVCompileNVVMIRToUCode) produced from air2nvvm's NVVM. No SPIR-V, no hook, no
 * driver export: what pb4-pb6 (shader/nvvm_graphics/pb/payload/blobs/README.md) showed the driver needs.
 *
 *   blob  = u32 inflated size | one zstd frame of:
 *   inner = "NVDANVVM" | NVuc (section pointers as offsets, total size at +0x18) | 748-byte state block [| GLVC tail]
 *           (this library: | NVG_S3_PAD zero bytes, no tail)
 *
 * The driver runs the NVuc it is given, takes the launch size from the state (+0x38), does not check the hash at
 * state +0x2a8 and needs no GLVC tail (pb5 y2). This library writes no tail.
 *
 * The zstd frame is written with raw (stored) blocks: a valid frame for any conforming decoder, without linking a
 * compressor; the driver takes it (pb7 w2, pb9). Still open before this is a capability: the key. A key of our own
 * gives VK_PIPELINE_COMPILE_REQUIRED (pb7 w3), and so does any driver key with one bit flipped (pb11), while a driver
 * key of another shader is taken (pb9 u3 with s1's key in P8's create info).
 *
 * A graphics pipeline exports one binary per stage (pb12: vertex and fragment), each this same container with the
 * NVuc of that stage and a state block that is the compute one with the launch words zero; the pipeline state
 * (render pass, formats, blend) comes from the create info. Key bytes 16-19 are the stage's slot (0 vertex,
 * 1 fragment, 5 compute): the driver uses them unchecked as an array index when it creates a pipeline from binaries
 * (pb11: a flipped high byte wrote 256 MiB past its array, eglcore +0xd46d3e), so they must always be exact.
 *
 * The state block either comes from a driver export of a compute pipeline of the same kind (template) or is the one
 * compute state every export seen so far has (nvg_s3_state_compute: pb2-pb8 exports), with the threadgroup bytes at
 * +0x44 (pb9: u3/u5 with the exports' other words and u2 with 0x44 alone run 4096/4096).
 * Fields the exports have not shown changing are not known yet, so nvg_s3_blob_build refuses an NVuc with a section
 * kind no export has carried (NVG_S3_UNSUPPORTED): MetalTest's NVuc show kind 24 with threadgroup memory, 60 and 21
 * with large threadgroup arrays or local memory, 23/55/58/83 with subgroup operations, and whether the state block
 * mirrors any of them needs exports of such pipelines (pb8). */
#ifndef NVG_S3_BLOB_H
#define NVG_S3_BLOB_H
#include <stddef.h>
#include <stdint.h>

#define NVG_S3_MAGIC "NVDANVVM"
#define NVG_S3_STATE_SIZE 748u
#define NVG_S3_STATE_LOCAL 0x38u                 /* u32 x, y, z */
#define NVG_S3_STATE_THREADGROUP 0x44u           /* u32 threadgroup memory bytes (pb8; pb9 u2: the only word it needs) */
#define NVG_S3_STATE_HASH 0x2a8u                 /* 12 bytes the driver does not check (pb4) */
/* zero bytes after the state block. Without them a tail-less raw-block blob crashed pipeline creation in 3 of 30
 * processes (pb16 r2/r8, pb17 r26: a count read past the state ran past a stack buffer, eglcore +0xc930xx); with 4096
 * of them, 0 of 20 (pb17 q), as compressed and tailed blobs (0 of 20, pb16) */
#define NVG_S3_PAD 4096u
#define NVG_S3_KEY_SIZE 20u                      /* the driver's own keys: 16 bytes + u32 stage slot */

/* NVuc stage word (u16 at +0x10) */
#define NVG_S3_STAGE_VERTEX 1
#define NVG_S3_STAGE_FRAGMENT 2
#define NVG_S3_STAGE_COMPUTE 5
#define NVG_S3_STAGE_MESH 9        /* pb31: air2nvvm's mt/mt2 through the driver (EXT mesh shader) */
#define NVG_S3_STAGE_TASK 10       /* pb35: the task (Metal object) stage of a task+mesh+fragment pipeline, key slot 6 */
#define NVG_S3_STAGE_TESS_CONTROL 6 /* pb48 (K1 2026-12-11 22:45): the tessellation control stage, key slot 3 */
#define NVG_S3_STAGE_TESS_EVAL 7    /* pb48: the tessellation evaluation stage, key slot 4 */

enum nvg_s3_status {
    NVG_S3_OK = 0,
    NVG_S3_BAD_NVUC = 1,      /* not an NVuc, or its sections do not fit in it */
    NVG_S3_BAD_TEMPLATE = 2,  /* the template is not a 620.70.06 compute pipeline binary this library can read */
    NVG_S3_NO_SPACE = 3,      /* out buffer too small: *out_size holds the size needed */
    NVG_S3_UNSUPPORTED = 4,   /* a stage this call does not build, or a section kind no export of that stage has shown */
};

/* The NVuc with each section pointer rewritten as an offset in the NVuc (nvuc.py normalize). An NVuc already
 * normalized is left as it is. Returns NVG_S3_OK and the total size (header +0x18) in *size. */
int nvg_s3_nvuc_normalize(uint8_t *uc, size_t len, size_t *size);

/* The compute state block every compute export of 620.70.06 seen so far has, with local size x, y, z. */
void nvg_s3_state_compute(uint8_t state[NVG_S3_STATE_SIZE], uint32_t x, uint32_t y, uint32_t z);

/* The compute state of NVGMetal's table layout (metal/core/nvg_device.c: set 0 = binding 640 uniform buffer dynamic,
 * the address table, and 48 B of push constants), whose fingerprint (layout_resolve.h lr_fp, model 5) is
 * NVG_S3_TABLE_LAYOUT_FP. pb40b ran a kernel of that layout with nvg_s3_state_compute's block, measured on storage
 * buffer layouts only, and faulted (Xid 13, MMU) reading the table from constant bank 2; pb40c exported the driver's
 * own pipelines of the layout (nvgl, nvgls: SPIR-V reading the table, 4096/4096; the compute donor, reading nothing):
 *   every pipeline of the layout   0x34 = 0 (0x10000 in the storage buffer exports), 0x50 = 0x100
 *   reading the table (bank 2)     0x30 = 1, 0x64 = 2, 0x68 = 3, 0x2dc = 5 (the donor: 0, 0, 0, 2)
 *   threadgroup memory             0x44 = bytes, 0x54 = 0x1000000, 0x58 = 0x100 (nvgls; pb8's s1 and s2 the same)
 * reads_table: the kernel loads the address table (air2nvvm's buffer_mask is not 0). */
#define NVG_S3_TABLE_LAYOUT_FP 0x6fc0f39f6161cb8aull
/* NVGMetal's fixed compute layout (metal/core/nvg_device.h: set 0 with every band of nvg_binding_abi.h, set 1 empty,
 * set 2 the heap; pb41). Its nvgl/nvgls/donor exports carry the same words as the table layout's, so a kernel that
 * reads only the table, push constants and threadgroup memory takes nvg_s3_state_compute_table here too. Kernels with
 * textures, samplers, storage textures or the heap do not: pb41's otex, oimg and oheap show words that follow what the
 * kernel uses, which pb42 swept: nvg_s3_state_compute_used (below), which nvg_shader uses for both layouts. */
#define NVG_S3_ARGS_LAYOUT_FP 0x0d2611a5200dfc98ull
/* The same compute layout with the tessellation stages (NVG_TESSELLATION=1: the heap set and the push range also carry
 * TESS_CONTROL|TESS_EVAL, which changes the fingerprint). pb50 (K1 11-dic 23:15, k1-results/oracles-20261211-231551)
 * exported pb41's compute pipelines under it: donor, nvgl, nvgls, otex, oimg, oheap carry exactly the words they carry
 * under NVG_S3_ARGS_LAYOUT_FP (tools/s3_states.py; the rows of test_s3_state.c), so the same rules apply. */
#define NVG_S3_ARGS_TESS_LAYOUT_FP 0xf3a76a5eb989f60cull
void nvg_s3_state_compute_table(uint8_t state[NVG_S3_STATE_SIZE], uint32_t x, uint32_t y, uint32_t z, uint32_t threadgroup_bytes,
                                int reads_table);

/* What a compute pipeline of NVGMetal's layouts uses, which the words below follow. pb42 swept them one at a time
 * against NVGMetal's compute layout (19 driver exports: push, table, textures with and without samplers, texelFetch,
 * textures past the bank-0 band, storage textures with and without the table or global memory, each heap binding,
 * a mix); with pb40c's (table layout: nvgl, nvgls, donor) and pb41's (otex, oimg, oheap) all 28 compute exports fit:
 *   0x30  = table | bank3 << 1 | bank4 << 2   (the descriptor banks past bank 0 the pipeline binds)
 *   0x34  = 0x10000 with a descriptor in bank 0, else 0
 *   0x50  = 0x100                               (every pipeline of these layouts)
 *   0x64  = 2 and 0x68 = bank0_16              when the code reads bank 0 (0 and 0: the donor, which reads nothing)
 *   0x2dc = 5 with global memory instructions, else 2 (cimgonly, oimg: storage textures and push only)
 *   0x44 = threadgroup bytes, and with any: 0x54 = 0x1000000, 0x58 = 0x100
 * A binding's bank is its descriptor kind in the layout the driver lowers with (layout entry word 1 + model, model 5:
 * word 6; layout_resolve.h): 0x30 bank 0 (textures 32..127 at c[0x0][0xd0 + 4n], samplers at c[0x0][0x50 + 4n], heap
 * bindings 0, 2, 3, 4), 1 bank 3 (storage textures 480+n, textures 128..159), 2 bank 4 (the heap's samplers); the
 * address table (binding 640, uniform buffer dynamic) is bank 2. */
struct nvg_s3_use {
    uint32_t bank0_16;   /* nvg_s3_compile_info */
    int table, bank0, bank3, bank4;
    int global;          /* nvg_s3_nvuc_memory: global load, store or atomic */
};
void nvg_s3_state_compute_used(uint8_t state[NVG_S3_STATE_SIZE], uint32_t x, uint32_t y, uint32_t z, uint32_t threadgroup_bytes,
                               const struct nvg_s3_use *use);

/* The state block of pb12's vertex and fragment exports (hash and tail words zero); pb31's mesh exports (mt, mt2) and
 * the fragment exports of their pipelines have it too. */
void nvg_s3_state_graphics(uint8_t state[NVG_S3_STATE_SIZE]);
/* A vertex or fragment stage of NVGMetal's graphics layout (pb41 otab/ostor/gdonor, pb42's seven fragment variants):
 * nvg_s3_state_graphics with 0x2dc = 5 when the stage has global memory instructions (fbda, fpush, otab: loads only)
 * and 0x5c = 1 when a fragment stage stores to a storage texture (fimg, fimgbda, ostor). Textures, samplers, the table
 * read alone and push constants change no word of a graphics stage (ftex, fubo). What a stage storing to global
 * memory, or a vertex stage storing anything, carries is not measured: nvg_shader refuses those. */
void nvg_s3_state_graphics_used(uint8_t state[NVG_S3_STATE_SIZE], int global, int fragment_surface_store);

/* Tessellation (pb48: 20 pipelines of VS + TCS + TES + FS, quad, triangle and isoline, three spacings, both windings, point
 * mode, a per-patch output, a second varying, 3 control points out; every state word the export differs from
 * nvg_s3_state_graphics in). The control stage's words do not depend on the pipeline: +0x004 = 4, +0x008 = 0x202,
 * +0x00c = 0x901 (and 0x2dc = 5 when it loads from global memory, the same rule as any graphics stage). The evaluation
 * stage's: +0x004 by domain (triangles 4, quads 7, isolines 0x8e7a), +0x008 by spacing (equal 0x202, fractional odd 0x8e7b,
 * fractional even 0x8e7c), +0x00c by the winding of the generated triangles (clockwise 0x900, counter-clockwise 0x901),
 * +0x010 = 1 in point mode. Nothing else changed with the number of varyings or control points. */
enum { NVG_S3_TESS_TRIANGLES = 0, NVG_S3_TESS_QUADS = 1, NVG_S3_TESS_ISOLINES = 2 };
enum { NVG_S3_TESS_EQUAL = 0, NVG_S3_TESS_ODD = 1, NVG_S3_TESS_EVEN = 2 };
struct nvg_s3_tess { int domain, spacing, ccw, point_mode; };
void nvg_s3_state_tess_control(uint8_t state[NVG_S3_STATE_SIZE], int global);
/* returns 0, or -1 when a field is out of range (the state is then left as nvg_s3_state_graphics) */
/* global: 0 no device memory, 1 device loads or stores (+0x2dc = 5), 2 both (+0x2dc = 8, pb50 tq_rst) */
int nvg_s3_state_tess_eval(uint8_t state[NVG_S3_STATE_SIZE], const struct nvg_s3_tess *t, int global);

/* The memory instructions of an NVuc's code, from the opcode classes nvdisasm named (nvg_s3_opclass.h). Returns
 * NVG_S3_OK or NVG_S3_BAD_NVUC. An opcode the table has never seen is taken as touching memory (global_load), the
 * prudent class, and the first one is in unknown_op / unknown_words (0: none) for the caller's log. */
/* instance_id: an ALD of a[0x2f8] (gl_InstanceIndex, Metal [[instance_id]]); flat_input: an IPA in constant mode (a
 * flat varying). pb43's exports name both: v_inst and v_quad's vertex (ALD a[0x2f8]) carry +0x000 = 0x10000, v_quad's
 * fragment (IPA.CONSTANT) +0x028 = 1, and the vertex index alone (v_const, ALD a[0x2fc]) or IPA.PASS change nothing. */
/* interlock_atom: a global store or atomic other than ATOMG.E.ADD 0x3a8 was seen (the fragment shader interlock's ticket
 * is one, with generic LD/ST: oracle ofsi, k1-results/vissum-20261215/ofsi) */
struct nvg_s3_mem { int global_load, global_store, surface_load, surface_store, generic, instance_id, flat_input, store_not_ticket, generic_store; uint32_t unknown_op, unknown_words[4]; };
/* generic LD/ST (class 5): taken as device memory, as an unknown opcode is (Isaac 16-dic, point 3): a load, and a store for
 * ST; the interlock's own ticket is taken out first (nvg_shader.c, oracle ofsi) */
static inline void nvg_s3_mem_generic_as_global(struct nvg_s3_mem *m) {
    if (!m->generic) return;
    m->global_load = 1;
    if (m->generic_store) m->global_store = 1;
    m->generic = 0;
}
int nvg_s3_nvuc_memory(const uint8_t *uc, size_t len, struct nvg_s3_mem *m);
/* The same from a stage's memory instructions (nvg_s3_nvuc_memory), with pb43's words: +0x000 = 0x10000 for a vertex
 * stage that reads the instance index, +0x028 = 1 for a fragment stage with a flat input. */
void nvg_s3_state_graphics_mem(uint8_t state[NVG_S3_STATE_SIZE], int fragment, const struct nvg_s3_mem *m);
/* A fragment stage under a pixel-ordered interlock (raster order groups): its generic LD/ST and ATOMG ticket are the
 * driver's, and the state adds +0x018 = 1 (oracle ofsi 15-dic: +0x018 = 1 +0x05c = 1 for ostor's code inside it) */
void nvg_s3_state_fragment_interlock(uint8_t state[NVG_S3_STATE_SIZE]);

/* 1 and the first section kind no export of the NVuc's stage has shown (what makes the builders return
 * NVG_S3_UNSUPPORTED), 0 when every kind is known or the NVuc is not one */
int nvg_s3_nvuc_unknown_kind(const uint8_t *uc, size_t len, uint32_t *kind);
/* For the log of that refusal: the stage, every section's kind and size, and the record (32 bytes) of the first unknown
 * one, as text (a section nobody has measured is read offline from this and from NVG_S3_DUMP_REFUSED's file) */
void nvg_s3_nvuc_describe(const uint8_t *uc, size_t len, char *out, size_t n);

/* NVG_S3_STAGE_* of an NVuc, or -1 when it is not an NVuc of a known stage. */
int nvg_s3_nvuc_stage(const uint8_t *uc, size_t len);

/* The state block of a driver-exported compute pipeline binary whose frame uses raw blocks or that this library wrote
 * (a compressed export needs a zstd decoder, which this library does not have: NVG_S3_BAD_TEMPLATE). */
int nvg_s3_state_from_blob(const uint8_t *blob, size_t len, uint8_t state[NVG_S3_STATE_SIZE]);

/* blob = u32 size + zstd frame (raw blocks) of "NVDANVVM" | normalized NVuc | state, with the state's local size set
 * to x, y, z and its tail words (0x2d0, 0x2d8, 0x2e0) zeroed. state NULL: nvg_s3_state_compute with threadgroup_bytes
 * (ignored with a state). out NULL or too
 * small: NVG_S3_NO_SPACE and *out_size = the size needed. */
int nvg_s3_blob_build(const uint8_t *uc, size_t uc_len, const uint8_t *state, uint32_t x, uint32_t y, uint32_t z,
                      uint32_t threadgroup_bytes, uint8_t *out, size_t *out_size);

/* A vertex, mesh or fragment stage's blob: "NVDANVVM" | normalized NVuc | nvg_s3_state_graphics, raw-block zstd. */
int nvg_s3_blob_build_graphics(const uint8_t *uc, size_t uc_len, uint8_t *out, size_t *out_size);
/* The same with a state block of the caller's (nvg_s3_state_graphics_used); NULL: nvg_s3_state_graphics. */
int nvg_s3_blob_build_graphics_state(const uint8_t *uc, size_t uc_len, const uint8_t *state, uint8_t *out, size_t *out_size);

/* Research form (pb9): the state block exactly as given (nothing set), and with NVG_S3_ANY_KIND an NVuc of any section
 * kind. Production code calls nvg_s3_blob_build. */
#define NVG_S3_ANY_KIND 1u
/* the shared memory a compute NVuc declares itself in section 60 (bytes, word 5 of its record; 0 without it): CoreImage's
 * lanczosDownH/V, 40 and 48 KiB, through the stitcher; the launch word NVG_S3_STATE_THREADGROUP must hold at least that */
uint32_t nvg_s3_nvuc_shared_bytes(const uint8_t *uc, size_t len);
/* what the launch word must hold: the kernel's declared threadgroup bytes and, after them (rounded to 128, the GLVC's
 * totalSharedMemory), the section 60 bytes, where the compiler spills with STS (gemv at O1/O2: STS at 0x200..0xc00 with
 * 512 declared and 2560 in section 60; with the larger of the two alone the top lanes read 0) */
uint32_t nvg_s3_shared_total(uint32_t declared, uint32_t section60);
int nvg_s3_blob_pack(const uint8_t *uc, size_t uc_len, const uint8_t state[NVG_S3_STATE_SIZE], unsigned flags,
                     uint8_t *out, size_t *out_size);

/* The inner bytes of a blob whose frame has only raw blocks (this library's own); NULL otherwise. *n = its size. */
const uint8_t *nvg_s3_blob_inner(const uint8_t *blob, size_t len, uint8_t *scratch, size_t scratch_len, size_t *n);

/* The slot a key carries in bytes 16-19 for an NVG_S3_STAGE_* (0xffffffff for anything else). */
uint32_t nvg_s3_key_slot(int stage);

/* A pipeline binary key of the driver's shape (16 bytes + u32 slot) from a 32-byte shader identity (design 03 §5:
 * SHA-256 of AIR function + constants + options + binding ABI): distinct shaders must not share a key, since the
 * driver inserts each binary into a cache by its key (eglcore +0xd46d92). The driver refuses keys it did not make
 * (pb7 w3, pb11), so this is not usable yet as a key the driver takes. */
void nvg_s3_key(const uint8_t identity[32], int stage, uint8_t key[NVG_S3_KEY_SIZE]);

#endif
