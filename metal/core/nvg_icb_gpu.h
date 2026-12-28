/* SPDX-License-Identifier: GPL-3.0-only */
/* nvg_icb_gpu.h - the memory of an indirect command buffer that kernels encode (M12 phase 2).
 *
 * An ICB that a kernel can reach (its gpuResourceID, or setIndirectCommandBuffer: in an argument buffer) gets a
 * device buffer: a 64-byte header, then one record per command. The ICB's handle in a shader is that buffer's
 * address. air2nvvm lowers Metal's encode intrinsics (air.*_render_command, air.*_compute_command,
 * air.get_size_command_buffer) to plain loads and stores at these offsets; the CPU encoder writes the same records;
 * executeCommandsInBuffer reads them on the GPU. Both sides use this header only. */
#ifndef NVG_ICB_GPU_H
#define NVG_ICB_GPU_H
#include <stdint.h>

#define NVG_ICBG_HEADER 64u                 /* u32 magic, u32 count, u32 kind (1 render, 2 compute), u32 record bytes */
#define NVG_ICBG_MAGIC 0x4e474943u          /* "CIGN" */
#define NVG_ICBG_H_COUNT 4u
#define NVG_ICBG_REC 640u

/* record offsets */
#define NVG_ICBG_FLAGS 0u                   /* u32 NVG_ICBG_F_* */
#define NVG_ICBG_PRIM 4u                    /* u32 MTLPrimitiveType */
#define NVG_ICBG_DRAW 8u                    /* u32[5], Vulkan's indirect layout: VkDrawIndirectCommand, or with
                                             * NVG_ICBG_F_INDEXED VkDrawIndexedIndirectCommand (firstIndex 0) */
#define NVG_ICBG_PSO 32u                    /* u64 pipeline's gpuResourceID, 0: inherited */
#define NVG_ICBG_INDEX 40u                  /* u64 index buffer address (indexed draws) */
#define NVG_ICBG_GRID 48u                   /* u32[3] threadgroups, or threads with NVG_ICBG_F_THREADS */
#define NVG_ICBG_TG 64u                     /* u32[3] threads per threadgroup */
#define NVG_ICBG_TGLEN 80u                  /* u32[NVG_ICBG_TGLEN_N] threadgroup memory lengths (0: not set) */
#define NVG_ICBG_TGLEN_N 8u
#define NVG_ICBG_VBUF 128u                  /* u64[31] vertex (render) or kernel (compute) buffer addresses */
#define NVG_ICBG_FBUF 376u                  /* u64[31] fragment buffer addresses */
#define NVG_ICBG_VSET 624u                  /* u32 bit n: vertex/kernel buffer n set */
#define NVG_ICBG_FSET 628u                  /* u32 bit n: fragment buffer n set */

enum {
    NVG_ICBG_F_ARMED = 1,                   /* a draw or a dispatch was encoded */
    NVG_ICBG_F_INDEXED = 2,
    NVG_ICBG_F_INDEX32 = 4,
    NVG_ICBG_F_BARRIER = 8,
    NVG_ICBG_F_THREADS = 16,                /* concurrentDispatchThreads (GRID counts threads) */
    NVG_ICBG_F_PSO = 32,                    /* a pipeline was set */
};

#if !defined(__cplusplus)
_Static_assert(NVG_ICBG_FSET + 8 <= NVG_ICBG_REC && NVG_ICBG_FBUF == NVG_ICBG_VBUF + 31 * 8 && NVG_ICBG_VSET == NVG_ICBG_FBUF + 31 * 8,
               "record layout");
#endif
static inline uint64_t nvg_icbg_record(uint32_t i) { return NVG_ICBG_HEADER + (uint64_t)i * NVG_ICBG_REC; }
static inline uint64_t nvg_icbg_bytes(uint32_t count) { return nvg_icbg_record(count); }
#endif
