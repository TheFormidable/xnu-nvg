/* SPDX-License-Identifier: Apache-2.0
 *
 * S3 (design metal/docs/03 §5): a VK_KHR_pipeline_binary blob for NVIDIA's proprietary ICD 620.70.06, built from an
 * NVuc that NVIDIA's own compiler (GLVCompileNVVMIRToUCode) produced from air2nvvm's NVVM. No SPIR-V, no hook, no
 * driver export: what pb4-pb6 (research/nvvm_graphics/pb/payload/blobs/README.md) showed the driver needs.
 *
 *   blob  = u32 inflated size | one zstd frame of:
 *   inner = "NVDANVVM" | NVuc (section pointers as offsets, total size at +0x18) | 748-byte state block [| GLVC tail]
 *
 * The driver runs the NVuc it is given, takes the launch size from the state (+0x38), does not check the hash at
 * state +0x2a8 and needs no GLVC tail (pb5 y2). This library writes no tail.
 *
 * The zstd frame is written with raw (stored) blocks: a valid frame for any conforming decoder, without linking a
 * compressor; the driver takes it (pb7 w2, pb9). Still open before this is a capability: the key (pb7 w3: a key of our
 * own gives VK_PIPELINE_COMPILE_REQUIRED) and an intermittent crash of the first probe process of a window (pb7, pb9).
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
#define NVG_S3_KEY_SIZE 20u                      /* the driver's own keys: 16 bytes + u32 5 */

enum nvg_s3_status {
    NVG_S3_OK = 0,
    NVG_S3_BAD_NVUC = 1,      /* not an NVuc, or its sections do not fit in it */
    NVG_S3_BAD_TEMPLATE = 2,  /* the template is not a 620.70.06 compute pipeline binary this library can read */
    NVG_S3_NO_SPACE = 3,      /* out buffer too small: *out_size holds the size needed */
    NVG_S3_UNSUPPORTED = 4,   /* not a compute NVuc (shader type 4), or a section kind no export has shown */
};

/* The NVuc with each section pointer rewritten as an offset in the NVuc (nvuc.py normalize). An NVuc already
 * normalized is left as it is. Returns NVG_S3_OK and the total size (header +0x18) in *size. */
int nvg_s3_nvuc_normalize(uint8_t *uc, size_t len, size_t *size);

/* The compute state block every compute export of 620.70.06 seen so far has, with local size x, y, z. */
void nvg_s3_state_compute(uint8_t state[NVG_S3_STATE_SIZE], uint32_t x, uint32_t y, uint32_t z);

/* The state block of a driver-exported compute pipeline binary whose frame uses raw blocks or that this library wrote
 * (a compressed export needs a zstd decoder, which this library does not have: NVG_S3_BAD_TEMPLATE). */
int nvg_s3_state_from_blob(const uint8_t *blob, size_t len, uint8_t state[NVG_S3_STATE_SIZE]);

/* blob = u32 size + zstd frame (raw blocks) of "NVDANVVM" | normalized NVuc | state, with the state's local size set
 * to x, y, z and its tail words (0x2d0, 0x2d8, 0x2e0) zeroed. state NULL: nvg_s3_state_compute with threadgroup_bytes
 * (ignored with a state). out NULL or too
 * small: NVG_S3_NO_SPACE and *out_size = the size needed. */
int nvg_s3_blob_build(const uint8_t *uc, size_t uc_len, const uint8_t *state, uint32_t x, uint32_t y, uint32_t z,
                      uint32_t threadgroup_bytes, uint8_t *out, size_t *out_size);

/* Research form (pb9): the state block exactly as given (nothing set), and with NVG_S3_ANY_KIND an NVuc of any section
 * kind. Production code calls nvg_s3_blob_build. */
#define NVG_S3_ANY_KIND 1u
int nvg_s3_blob_pack(const uint8_t *uc, size_t uc_len, const uint8_t state[NVG_S3_STATE_SIZE], unsigned flags,
                     uint8_t *out, size_t *out_size);

/* The inner bytes of a blob whose frame has only raw blocks (this library's own); NULL otherwise. *n = its size. */
const uint8_t *nvg_s3_blob_inner(const uint8_t *blob, size_t len, uint8_t *scratch, size_t scratch_len, size_t *n);

/* A pipeline binary key of the driver's shape (16 bytes + u32 5) from a 32-byte shader identity (design 03 §5:
 * SHA-256 of AIR function + constants + options + binding ABI): distinct shaders must not share a key, since the
 * driver may keep binaries by key in its internal cache. */
void nvg_s3_key(const uint8_t identity[32], uint8_t key[NVG_S3_KEY_SIZE]);

#endif
