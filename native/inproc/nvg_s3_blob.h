/* SPDX-License-Identifier: Apache-2.0
 *
 * S3 (design metal/docs/03 §5): a VK_KHR_pipeline_binary blob for NVIDIA's proprietary ICD 620.70.06, built from an
 * NVuc that NVIDIA's own compiler (GLVCompileNVVMIRToUCode) produced from air2nvvm's NVVM. No SPIR-V, no hook, no
 * driver export: what pb4-pb6 (research/nvvm_graphics/pb/payload/blobs/README.md) showed the driver needs.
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
 * textures, samplers, storage textures or the heap do not: pb41's otex (0x30 = 1, 0x34 = 0x10000, 0x68 = 0xe), oimg
 * (0x30 = 3, 0x68 = 4, 0x2dc = 2) and oheap (0x30 = 5, 0x34 = 0x10000, 0x68 = 0x28) show words that follow what the
 * kernel uses, one export each, not enough to write them yet. */
#define NVG_S3_ARGS_LAYOUT_FP 0x0d2611a5200dfc98ull
void nvg_s3_state_compute_table(uint8_t state[NVG_S3_STATE_SIZE], uint32_t x, uint32_t y, uint32_t z, uint32_t threadgroup_bytes,
                                int reads_table);

/* The state block of pb12's vertex and fragment exports (hash and tail words zero); pb31's mesh exports (mt, mt2) and
 * the fragment exports of their pipelines have it too. */
void nvg_s3_state_graphics(uint8_t state[NVG_S3_STATE_SIZE]);

/* 1 and the first section kind no export of the NVuc's stage has shown (what makes the builders return
 * NVG_S3_UNSUPPORTED), 0 when every kind is known or the NVuc is not one */
int nvg_s3_nvuc_unknown_kind(const uint8_t *uc, size_t len, uint32_t *kind);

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

/* Research form (pb9): the state block exactly as given (nothing set), and with NVG_S3_ANY_KIND an NVuc of any section
 * kind. Production code calls nvg_s3_blob_build. */
#define NVG_S3_ANY_KIND 1u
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
