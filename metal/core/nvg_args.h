/* SPDX-License-Identifier: GPL-3.0-only */
/* nvg-core, package "argumentos" (NVGMetal F2-F4): argument buffers tier 2, useResource/useHeap, indirect work,
 * no-copy buffers and pipeline reflection. Design: 2508c38b:docs/historico/diseno/02-modelo-ejecucion.md §2.2 and §3; README-args.md.
 *
 *  - Set 2, the device's bindless heap (Binding ABI v2): one descriptor set per device, created once and never moved,
 *    UPDATE_AFTER_BIND | PARTIALLY_BOUND | UPDATE_UNUSED_WHILE_PENDING on every binding. Binding 0 sampled images,
 *    1 samplers, 2 storage images, 3 uniform texel buffers, 4 storage texel buffers. A texture has ONE index (its
 *    MTLResourceID, gpuResourceID) valid in bindings 0, 2, 3 and 4 alike; a sampler has one in binding 1. Index 0 is
 *    "no resource" in both spaces. air2nvvm reads the low 17 bits of a texture handle and the low 11 bits of a
 *    sampler handle that an argument buffer holds. Image descriptors are written with VK_IMAGE_LAYOUT_GENERAL: every
 *    shader access to a texture is declared GENERAL by the textures package. An index released waits for the GPU to
 *    finish everything submitted until then before it is handed out again.
 *  - Argument buffers: memory of the app holding GPU addresses (buffers) and MTLResourceID values (textures,
 *    samplers), 8 bytes each, read by the shader as they are. MTLArgumentEncoder only computes the layout and writes
 *    those values; nothing is translated at draw or dispatch time.
 *  - useResource/useResources/useHeap: the resources become uses of every barrier point of the encoder until it ends
 *    (Metal's rule for resources reached through argument buffers). Images are used in GENERAL.
 *  - Indirect work: dispatchThreadgroupsWithIndirectBuffer (the grid comes from the GPU: the push words carry air2nvvm's
 *    bit-31 encoding, so threads_per_grid and threadgroups_per_grid are computed from the hardware's group count),
 *    drawPrimitives/drawIndexedPrimitives with an indirect buffer (MTLDraw*IndirectArguments have the layout of
 *    VkDraw*IndirectCommand). dispatchThreadsWithIndirectBuffer is refused: its edges are only known on the GPU.
 *  - newBufferWithBytesNoCopy: the app's pages imported with VK_EXT_external_memory_host, nothing copied. Without the
 *    extension, or with a pointer or length the driver cannot import, it is refused with the reason (a copy would
 *    break Metal's shared-memory contract).
 *  - Reflection: air2nvvm's --reflect JSON read into C (nvg_args_reflect_parse).
 * Everything NVGMetal does not support fails visibly: -1 with the reason, or the command buffer's error. */
#ifndef NVG_ARGS_H
#define NVG_ARGS_H
#include <stddef.h>
#include <stdint.h>
#include <vulkan/vulkan_core.h>
#include "nvg_device.h"

/* ---- set 2: the bindless heap -------------------------------------------------------------------------------------- */
enum {   /* bindings of set 2 (nvg_device.h: the integrator's heap layout, NVG_HEAP_BINDINGS of them) */
    NVG_HEAP_BIND_SAMPLED = 0, NVG_HEAP_BIND_SAMPLERS = 1, NVG_HEAP_BIND_STORAGE = 2, NVG_HEAP_BIND_UNIFORM_TEXELS = 3,
    NVG_HEAP_BIND_STORAGE_TEXELS = 4
};
enum { NVG_ARGS_HEAP_TEXTURE = 0, NVG_ARGS_HEAP_SAMPLER = 1 };
#define NVG_ARGS_TEXTURE_INDEX_MASK 0x1ffffu   /* what air2nvvm reads of a texture handle */
#define NVG_ARGS_SAMPLER_INDEX_MASK 0x7ffu     /* and of a sampler handle */

struct nvg_args_heap_info {
    uint32_t ok;                          /* the heap exists */
    uint32_t count[NVG_HEAP_BINDINGS];    /* descriptors per binding: the ABI's, within the device's limits */
    uint32_t textures, samplers;          /* usable indices of each space (index 0 excluded) */
    uint32_t live_textures, live_samplers;
    char why[160];                        /* when !ok: why the device has no heap */
};
/* The heap's descriptor set (pool and set made on first call, on the device's heap layout nvg_device_heap_layout,
 * with a valid placeholder descriptor at index 0 of every binding); VK_NULL_HANDLE when it could not be made
 * (info.why says why). The first call also registers the package's nvg_args_hook: from then on every dispatch and
 * draw binds the heap at set 2 and adds the encoder's useResource/useHeap uses to its barrier point. */
VkDescriptorSet nvg_args_heap_set(struct nvg_device *d);
struct nvg_args_heap_info nvg_args_heap_info(struct nvg_device *d);
/* A texture's index: sampled (or VK_NULL_HANDLE) at binding 0, storage (or VK_NULL_HANDLE) at binding 2. 0 on failure,
 * with the reason. */
uint32_t nvg_args_heap_texture(struct nvg_device *d, VkImageView sampled, VkImageView storage, char *why, size_t why_len);
/* The same with the storage views of levels 1..nlv at index + 1..nlv of binding 2: a Metal shader that writes or reads
 * a storage texture's level by its lod takes the descriptor at index + lod (air2nvvm, the levels table at address-table
 * entry 31, nvg_texture_levels_table). The nlv + 1 indices are released one by one. */
uint32_t nvg_args_heap_texture_levels(struct nvg_device *d, VkImageView sampled, VkImageView storage, const VkImageView *lv,
                                      uint32_t nlv, char *why, size_t why_len);
void nvg_args_heap_update_levels(struct nvg_device *d, uint32_t index, const VkImageView *lv, uint32_t nlv);
/* Rewrites the views of an index that exists (the VRAM pager moved the image). Only when no command buffer holds it. */
void nvg_args_heap_update_texture(struct nvg_device *d, uint32_t index, VkImageView sampled, VkImageView storage);
/* A texture buffer's index (same space as textures): uniform texel view at 3, storage texel view at 4. */
uint32_t nvg_args_heap_texel_buffer(struct nvg_device *d, VkBufferView uniform, VkBufferView storage, char *why, size_t why_len);
uint32_t nvg_args_heap_sampler(struct nvg_device *d, VkSampler s, char *why, size_t why_len);
/* B5: an index that exists written again on a rebuilt device */
void nvg_args_heap_update_texel(struct nvg_device *d, uint32_t index, VkBufferView uniform, VkBufferView storage);
void nvg_args_heap_update_sampler(struct nvg_device *d, uint32_t index, VkSampler smp);
/* The index dies now; it is handed out again once the GPU finished everything submitted until this call. */
void nvg_args_heap_release(struct nvg_device *d, int kind, uint32_t index);
/* Binds set 2 in cb (every NVGMetal pipeline layout has the heap at set 2). -1 (and the command buffer's
 * error) without a heap. The hook's prepare calls it before each dispatch and draw; it binds only when cb, the layout or
 * the heap's set changed since the last bind in this encoder (binding sets 0 and 1 with the same layout does not
 * disturb set 2; a layout switch, a new VkCommandBuffer or the end of the encoder makes it bind again). */
int nvg_args_bind_heap(struct nvg_cmd *c, VkCommandBuffer cb, VkPipelineBindPoint bp, VkPipelineLayout layout);
/* Registers the package's hook now (otherwise done by the first heap call). */
void nvg_args_attach(struct nvg_device *d);

/* ---- useResource / useHeap --------------------------------------------------------------------------------------- */
enum { NVG_USAGE_READ = 1, NVG_USAGE_WRITE = 2, NVG_USAGE_SAMPLE = 4 };   /* MTLResourceUsage */
/* The resource (a buffer, a texture, a tracked heap: any rid the queue's tracker knows) is used by every barrier
 * point of the current encoder until nvg_args_encoder_end, at stages (NVG_STAGE_*) with usage. Untracked resources
 * (rid 0) are accepted and ignored, as Metal does. -1 (command buffer's error) for a rid the tracker does not know. */
int nvg_args_use(struct nvg_cmd *c, nvg_rid rid, uint32_t usage, uint64_t stages);
/* The current encoder's uses (valid until the next nvg_args_use or nvg_args_encoder_end); their count. */
size_t nvg_args_encoder_uses(struct nvg_cmd *c, const struct nvg_hz_use **u);
void nvg_args_encoder_end(struct nvg_cmd *c);

/* ---- argument encoders ------------------------------------------------------------------------------------------- */
/* MTLDataType values the layout needs */
enum {
    NVG_DT_STRUCT = 1, NVG_DT_ARRAY = 2, NVG_DT_FLOAT = 3, NVG_DT_HALF = 16, NVG_DT_INT = 29, NVG_DT_UINT = 33,
    NVG_DT_SHORT = 37, NVG_DT_USHORT = 41, NVG_DT_CHAR = 45, NVG_DT_UCHAR = 49, NVG_DT_BOOL = 53, NVG_DT_TEXTURE = 58,
    NVG_DT_SAMPLER = 59, NVG_DT_POINTER = 60, NVG_DT_R8UNORM = 62, NVG_DT_RGB9E5FLOAT = 77, NVG_DT_RENDER_PIPELINE = 78,
    NVG_DT_COMPUTE_PIPELINE = 79, NVG_DT_INDIRECT_COMMAND_BUFFER = 80, NVG_DT_LONG = 81, NVG_DT_ULONG = 85,
    NVG_DT_VISIBLE_FUNCTION_TABLE = 115, NVG_DT_INTERSECTION_FUNCTION_TABLE = 116,
    NVG_DT_PRIMITIVE_ACCELERATION_STRUCTURE = 117, NVG_DT_INSTANCE_ACCELERATION_STRUCTURE = 118, NVG_DT_BFLOAT = 121
};
/* Size and alignment of a constant of an MTLDataType as Metal lays it out (float3 takes 16); 0 for a type that is not
 * a plain constant (handles, structs, arrays, tables). */
uint32_t nvg_args_type_size(uint32_t data_type, uint32_t *align);

struct nvg_arg_desc {                   /* MTLArgumentDescriptor */
    uint32_t data_type, index, array_length, access, texture_type;
    uint32_t constant_block_alignment;
};
struct nvg_arg_member {                 /* one argument of an encoder: indices [index, index + count) */
    uint32_t index, count;
    uint32_t data_type;
    uint32_t offset, stride, size;      /* element k at offset + k * stride, size bytes */
};
struct nvg_arg_layout {
    uint32_t length, alignment;         /* encodedLength, alignment */
    uint32_t count;
    struct nvg_arg_member m[];
};
/* The layout of newArgumentEncoderWithArguments: (Metal's rule: arguments in index order, each at its natural
 * alignment, handles 8 bytes). NULL with the reason for what Metal or NVGMetal refuses (overlapping indices, inline
 * structs whose size a descriptor does not give, pipelines and function or intersection tables, acceleration
 * structures). Free with free(). */
struct nvg_arg_layout *nvg_args_layout(const struct nvg_arg_desc *a, uint32_t n, char *why, size_t why_len);
/* The member holding [[id(index)]] and the element's offset; NULL when no member does. */
const struct nvg_arg_member *nvg_args_find(const struct nvg_arg_layout *l, uint32_t index, uint32_t *offset);
/* What an encoder writes for each kind of element (as the shader reads it) */
static inline void nvg_args_put64(void *base, uint32_t offset, uint64_t v)
{
    uint8_t *p = (uint8_t *)base + offset;
    for (int i = 0; i < 8; i++) p[i] = (uint8_t)(v >> (8 * i));
}

/* ---- indirect work ----------------------------------------------------------------------------------------------- */
/* dispatchThreadgroupsWithIndirectBuffer: b holds MTLDispatchThreadgroupsIndirectArguments (3 x u32) at off (a
 * multiple of 4). Uses the compute encoder's state like nvg_compute_dispatch_groups. -1 on a refused use (the command
 * buffer's error says why). */
int nvg_args_dispatch_indirect(struct nvg_cmd *c, const struct nvg_buffer *b, uint64_t off, const uint32_t tg[3]);
int nvg_args_dispatch_indirect_table(struct nvg_cmd *c, const struct nvg_buffer *b, uint64_t off, const uint32_t tg[3],
                                     const struct nvg_buffer *table, uint64_t toff);
/* the push words of an indirect dispatch (air2nvvm's bit-31 encoding) */
void nvg_args_indirect_push(const uint32_t tg[3], uint32_t w[12]);
/* The use an indirect draw's buffer adds to the render encoder's barrier point. */
struct nvg_hz_use nvg_args_indirect_use(const struct nvg_buffer *b);
/* drawPrimitives:indirectBuffer: and drawIndexedPrimitives:...:indirectBuffer: recorded into cb (the render
 * package's command buffer, with pipeline, state, vertex and index buffers bound). 16 bytes (draw) or 20 bytes
 * (indexed) at off, a multiple of 4. -1 on a refused use (command buffer's error). */
int nvg_args_draw_indirect(struct nvg_cmd *c, VkCommandBuffer cb, const struct nvg_buffer *b, uint64_t off);
int nvg_args_draw_indexed_indirect(struct nvg_cmd *c, VkCommandBuffer cb, const struct nvg_buffer *b, uint64_t off);
int nvg_args_draw_indirect_n(struct nvg_cmd *c, VkCommandBuffer cb, const struct nvg_buffer *b, uint64_t off, uint32_t count,
                             uint32_t stride, int indexed);

/* ---- no-copy buffers ------------------------------------------------------------------------------------------- */
/* A Shared buffer over the app's own pages (newBufferWithBytesNoCopy): the pages imported as VkDeviceMemory, the
 * buffer created for that import and placed on it (a foreign buffer: nvg_buffer_destroy never frees its memory).
 * p and length multiples of the driver's minImportedHostPointerAlignment (a page). 0, or a VkResult, or -1 with the
 * reason; *nc is the import, given back to nvg_args_nocopy_destroy. */
struct nvg_nocopy;
/* B5: the nocopy is a package's own (dropped and made again by it on a rebuild), not the app's */
void nvg_args_nocopy_internal(struct nvg_device *d, struct nvg_nocopy *nc);
/* B5: the import's opaque capture address (0: none; the buffer's own is nvg_buffer.capture) */
uint64_t nvg_args_nocopy_capture(const struct nvg_nocopy *nc);
int nvg_args_buffer_nocopy(struct nvg_device *d, void *p, uint64_t length, struct nvg_buffer **out, struct nvg_nocopy **nc,
                           char *why, size_t why_len);
/* Destroys the buffer, then, once the GPU finished with it, frees the import and runs done(ctx) (Metal's deallocator,
 * on no particular thread, without nvg-core's locks). done may be NULL. */
void nvg_args_nocopy_destroy(struct nvg_device *d, struct nvg_buffer *b, struct nvg_nocopy *nc, void (*done)(void *ctx), void *ctx);

/* ---- reflection (air2nvvm --reflect "arguments") ---------------------------------------------------------------- */
enum { NVG_ARG_BUFFER = 0, NVG_ARG_THREADGROUP = 1, NVG_ARG_TEXTURE = 2, NVG_ARG_SAMPLER = 3, NVG_ARG_DATA = 4 };   /* MTLBindingType, + data */
enum { NVG_BIND_READ = 0, NVG_BIND_READ_WRITE = 1, NVG_BIND_WRITE = 2 };                                     /* MTLBindingAccess */
struct nvg_reflect_member {             /* a member of a buffer's struct (air.struct_type_info): argument buffers
                                           ("argbuf") and plain buffers ("members") */
    char name[64], type_name[64];
    int32_t id;                         /* [[id(n)]] of a resource member, -1 for plain data */
    uint32_t kind, access, offset, count, size, array;   /* count elements of size bytes from offset */
    uint32_t data_type, texture_type;   /* MTLDataType / MTLTextureType from type_name (0 / UINT32_MAX when unknown) */
    uint32_t nmembers;                  /* a member that is itself a struct: its members (offsets within it) */
    struct nvg_reflect_member *members;
};
struct nvg_reflect_arg {
    char name[64], type_name[96];
    uint32_t kind, index, count, access, address_space, data_size, alignment, buffer_size, indirect;
    uint32_t data_type, texture_type;
    uint32_t nmembers;                  /* its struct's members: an argument buffer's, or a plain buffer's */
    struct nvg_reflect_member *members;
};
struct nvg_reflect {
    char stage[16];
    uint32_t local[3], buffer_mask, shared_bytes, own_shared_bytes, max_total_threads;
    uint32_t has_arguments;             /* the JSON has "arguments" (air2nvvm 8677801 and later) */
    uint32_t nargs;
    struct nvg_reflect_arg *args;
};
/* Parses the JSON; 0, or -1 with the reason for malformed or not "ok" input. Free with nvg_reflect_free. */
int nvg_reflect_parse(const char *json, size_t len, struct nvg_reflect *out, char *why, size_t why_len);
void nvg_reflect_free(struct nvg_reflect *r);
/* MTLDataType of an AIR scalar/vector/matrix spelling ("float4", "half", "uint2", "float4x4", "bool"); 0 when none */
uint32_t nvg_reflect_data_type(const char *type_name);
/* MTLTextureType of an AIR texture spelling ("texture2d<float, sample>", "depthcube_array<float>"); UINT32_MAX when none */
uint32_t nvg_reflect_texture_type(const char *type_name);
/* SEL-002: MTLPointerType of a buffer argument or of a buffer member of an argument buffer: what it points at (a struct, or
 * the MTLDataType of its element), the element's size and alignment, its access, and whether it points at an argument
 * buffer. 0, or -1 when it is not a buffer. */
struct nvg_reflect_pointer { uint32_t element_type, data_size, alignment, access, is_argument_buffer; };
int nvg_reflect_arg_pointer(const struct nvg_reflect_arg *a, struct nvg_reflect_pointer *out);
int nvg_reflect_member_pointer(const struct nvg_reflect_member *m, struct nvg_reflect_pointer *out);
/* MTLDataType of a texture's components ("depth2d<float>" Float, "texture2d<half, sample>" Half): textureDataType; 0 when none */
uint32_t nvg_reflect_texture_data_type(const char *type_name);
/* 1 for a depth texture spelling (depth2d, depthcube, ...): isDepthTexture */
int nvg_reflect_texture_is_depth(const char *type_name);
/* elements of an array member (a C array, or a metal::array of handles: count 1 and the whole array's size); 0 when
 * the member is not an array. *stride gets the element size. */
uint32_t nvg_reflect_member_array_length(const struct nvg_reflect_member *m, uint32_t *stride);
/* The layout an encoder of argument buffer [[buffer(index)]] has, from its members as the compiler placed them
 * (newArgumentEncoderWithBufferIndex:). NULL with the reason when the function has no such argument buffer or the
 * reflection has no "arguments". Free with free(). */
struct nvg_arg_layout *nvg_reflect_arg_layout(const struct nvg_reflect *r, uint32_t buffer_index, char *why, size_t why_len);
#endif
