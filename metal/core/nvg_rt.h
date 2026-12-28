/* SPDX-License-Identifier: GPL-3.0-only */
/* nvg-core, package "rt" (ray tracing): MTLAccelerationStructure over VK_KHR_acceleration_structure and its builds, refits,
 * copies and compactions on the command buffer. Design and limits: README-rt.md.
 *
 *  - Opt-in: the device enables VK_KHR_acceleration_structure + VK_KHR_ray_query + VK_KHR_deferred_host_operations only
 *    when it is created with NVG_DEV_RAY_TRACING (nvg_device_caps.accel_struct says it did). Nothing here is emulated.
 *  - An acceleration structure is a Private buffer (its storage, VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_STORAGE_BIT_KHR)
 *    and a VkAccelerationStructureKHR made on it at the first build or copy, when its type (bottom or top) is known:
 *    Metal's newAccelerationStructureWithSize: has no type. Its GPU address is the storage buffer's address and the
 *    package refuses to go on if the driver's vkGetAccelerationStructureDeviceAddressKHR says otherwise. That address is
 *    what a shader finds in the argument table ([[buffer(n)]] of an acceleration_structure<> argument) and in argument
 *    buffers (the u64 of the structure).
 *  - Metal's descriptors are not Vulkan's: instance descriptors (column-major packed 4x3 matrix, 32-bit mask and ids,
 *    an index into the instanced structures) and triangle transformation matrices are converted to Vulkan's layouts
 *    by a compute kernel (nvg_as_convert.comp) when the build executes, so the buffers may be Private or GPU-written.
 *    As Metal's hardware, only the low 8 bits of a mask and 24 of an id count; an index outside the instanced
 *    structures gives an inactive instance.
 *  - Refused with the reason, never approximated: motion blur, motion instance descriptors, curves, 32-bit
 *    ranges the hardware lacks (instance mask above 8 bits, user id above 24), vertex formats Vulkan cannot build from,
 *    unaligned addresses. */
#ifndef NVG_RT_H
#define NVG_RT_H
#include <stddef.h>
#include <stdint.h>
#include "nvg_device.h"

struct nvg_as;

enum { NVG_AS_PRIMITIVE = 1, NVG_AS_INSTANCE = 2 };                       /* the descriptor's type */
/* motion geometry (Metal's keyframed descriptors), which ray queries do not have: boxes over all the keyframes, and the
 * shader does the rest at the ray's time. Table entries are the curve entry's layout; with NVG_AS_MOTION the addresses
 * point into the structure's data buffer, where 16 bytes before `points` hold {float start, end; uint32 keys, key_bytes}.
 *   triangles (mathlib/motion_rt.c): points: keyframe 0's vertices, radii: bytes per keyframe, radius_stride: keyframes;
 *   boxes (the app's intersection function computes the hit): the same, over boxes;
 *   curves (mathlib/curve_rt.c): points, radii: keyframe 0's, both key_bytes apart; the curve flags as they are */
enum { NVG_AS_GEOM_TRIANGLES = 1, NVG_AS_GEOM_BOXES = 2, NVG_AS_GEOM_CURVES = 3, NVG_AS_GEOM_MOTION_TRIANGLES = 4,
       NVG_AS_GEOM_MOTION_BOXES = 5, NVG_AS_GEOM_MOTION_CURVES = 6 };
#define NVG_AS_MOTION              0x80000000u
#define NVG_AS_MOTION_VANISH_START 0x40000000u
#define NVG_AS_MOTION_VANISH_END   0x20000000u
#define NVG_AS_MOTION_BOXES        0x10000000u
#define NVG_AS_MOTION_CURVES       0x08000000u
/* triangles only */
#define NVG_AS_MOTION_TRANSFORM    0x04000000u   /* the geometry's 3x4 matrix is in the 48 bytes before the header */
#define NVG_AS_MOTION_ROW_MAJOR    0x02000000u
#define NVG_AS_MOTION_OPAQUE       8u
#define NVG_AS_MOTION_HALF         0x100u
#define NVG_AS_MOTION_INDEX32      0x400u
/* a curve geometry's flags word: MTLCurveBasis, points per segment (2..4), MTLCurveType, MTLCurveEndCaps, formats */
#define NVG_AS_CURVE_FLAGS(basis, points, flat, caps, half_points, half_radii, index32) \
    ((basis) | (points) << 2 | (flat) << 5 | (caps) << 6 | (half_points) << 8 | (half_radii) << 9 | (index32) << 10)
/* the table a primitive structure with curves or primitive data keeps, one entry per geometry (flags 0: not a curve) */
struct nvg_as_curve_entry { uint64_t points, radii, indices; uint32_t point_stride, radius_stride, flags, segments; };
/* MTLAccelerationStructureUsage */
#define NVG_AS_USAGE_REFIT          1u
#define NVG_AS_USAGE_PREFER_FAST_BUILD 2u
#define NVG_AS_USAGE_EXTENDED_LIMITS   4u
/* MTLAccelerationStructureInstanceOptions */
#define NVG_AS_INST_DISABLE_CULL    1u
#define NVG_AS_INST_FRONT_CCW       2u
#define NVG_AS_INST_OPAQUE          4u
#define NVG_AS_INST_NON_OPAQUE      8u
/* MTLAccelerationStructureInstanceDescriptorType */
/* Motion instances are not in the hardware's structure (mask 0 there): the shader traces each one's structure with the ray
 * moved by the instance's transform at the ray's time (mathlib/motion_rt.c), one after another */
enum { NVG_AS_INSTANCE_DEFAULT = 0, NVG_AS_INSTANCE_USER_ID = 1, NVG_AS_INSTANCE_MOTION = 2, NVG_AS_INSTANCE_INDIRECT = 3,
       NVG_AS_INSTANCE_INDIRECT_MOTION = 4 };
/* MTLAttributeFormat values a vertex position can have (Vulkan builds from Float2, Float3, Half2, Half4, Short2/4Normalized) */
enum { NVG_AS_VF_HALF2 = 25, NVG_AS_VF_HALF4 = 27, NVG_AS_VF_FLOAT2 = 29, NVG_AS_VF_FLOAT3 = 30,
       NVG_AS_VF_HALF3 = 26, NVG_AS_VF_SHORT2N = 22, NVG_AS_VF_SHORT4N = 24 };

struct nvg_as_geometry {
    uint32_t kind;                              /* NVG_AS_GEOM_* */
    uint32_t count;                             /* triangleCount or boundingBoxCount */
    uint32_t opaque;                            /* geometry's opaque flag */
    uint32_t allow_duplicate;                   /* allowDuplicateIntersectionFunctionInvocation (Metal's default: 1) */
    uint32_t ift_offset;                        /* intersectionFunctionTableOffset (kept for the intersection-function tables) */
    /* primitiveDataBuffer: data_size bytes per primitive, data_stride apart; copied into the structure at build */
    const struct nvg_buffer *data; uint64_t data_offset; uint32_t data_stride, data_size;
    /* triangles: vertex stride 0 = tightly packed; index NULL = no indices; index_type 0 UInt16, 1 UInt32 (MTLIndexType) */
    const struct nvg_buffer *vertex; uint64_t vertex_offset; uint32_t vertex_stride, vertex_format;
    uint32_t vertex_count;                      /* vertices the buffer holds, when known (0: bounded by the buffer's length) */
    const struct nvg_buffer *index; uint64_t index_offset; uint32_t index_type;
    const struct nvg_buffer *transform; uint64_t transform_offset; uint32_t transform_row_major;   /* packed 4x3, 48 bytes */
    /* boxes: MTLAxisAlignedBoundingBox (packed min and max), stride 0 = 24 */
    const struct nvg_buffer *boxes; uint64_t boxes_offset; uint32_t boxes_stride;
    /* curves (count = segments): float3/half3 points, float/half radii, one first-point index per segment */
    const struct nvg_buffer *points, *radii; uint64_t points_offset, radii_offset; uint32_t points_stride, radii_stride, curve_flags;
    /* motion geometry: keys keyframes (>= 2) of vertex, box or control point buffers (and of radius buffers for curves),
     * laid out as the fields above say; curves give their control point count in vertex_count */
    const struct nvg_buffer *const *key_vertex; const uint64_t *key_offset; uint32_t keys;
    const struct nvg_buffer *const *key_radii; const uint64_t *radii_key_offset;
};
struct nvg_as_desc {
    uint32_t type;                              /* NVG_AS_PRIMITIVE or NVG_AS_INSTANCE */
    uint32_t usage;                             /* NVG_AS_USAGE_* */
    const struct nvg_as_geometry *geom; uint32_t ngeom;   /* primitive */
    /* instance: the descriptor buffer is read when the build executes */
    uint32_t ninstances;
    const struct nvg_buffer *instances; uint64_t instances_offset; uint32_t instance_stride;   /* 0: the type's size */
    uint32_t instance_type;                     /* NVG_AS_INSTANCE_* */
    uint32_t matrix_row_major;                  /* MTLMatrixLayout of the instance matrices: 0 column major (Metal's default), 1 row major */
    struct nvg_as *const *blas; uint32_t nblas; /* instancedAccelerationStructures */
    const struct nvg_buffer *count; uint64_t count_offset;   /* indirect: the instance count (ninstances is the maximum) */
    /* motion instances: ntransforms transforms, transforms_stride apart (0: their size): packed 4x3 matrices
     * (matrix_row_major), or, with transforms_component, Metal's {scale, shear, pivot, rotation quaternion, translation}
     * (16 floats), applied as translation * rotation * {scale and shear (xy, xz, yz), then pivot} */
    const struct nvg_buffer *transforms; uint64_t transforms_offset; uint32_t transforms_stride, ntransforms, transforms_component;
    /* primitive with moving triangles: the keyframes' time range; vanish: MOTION_VANISH_START | _END (else clamped) */
    float motion_start, motion_end; uint32_t motion_vanish;
};
struct nvg_as_sizes { uint64_t as_size, build_scratch, refit_scratch; };

/* 0, or the GPU address of the structure's curve table (struct nvg_as_curve_entry per geometry) */
VkDeviceAddress nvg_as_curve_table(const struct nvg_as *as);
/* the bytes of a structure's storage before the structure: the shader reads at (structure address - NVG_AS_HEADER) the
 * address of a per-instance array of curve tables (0: none), and in the 8 bytes after it the address of the motion
 * instances' list (0: none; layout in nvg_as_convert.comp) */
#define NVG_AS_HEADER 256u
/* 1 when the device can build acceleration structures (caps.accel_struct) */
int nvg_rt_supported(const struct nvg_device *d);
/* accelerationStructureSizesWithDescriptor: 0, or -1 with the reason. Needs no buffers. */
int nvg_as_sizes(struct nvg_device *d, const struct nvg_as_desc *desc, struct nvg_as_sizes *out, char *why, size_t why_len);
/* newAccelerationStructureWithSize: / WithDescriptor: (size from nvg_as_sizes). 0, or -1 / a VkResult. */
int nvg_as_create(struct nvg_device *d, uint64_t size, struct nvg_as **out, char *why, size_t why_len);
/* releases the structure; the GPU may still use it (freed when the work submitted so far completed) */
void nvg_as_destroy(struct nvg_device *d, struct nvg_as *as);
uint64_t nvg_as_size(const struct nvg_as *as);
VkDeviceAddress nvg_as_address(const struct nvg_as *as);            /* the structure's GPU address (its storage's) */
const struct nvg_buffer *nvg_as_storage(const struct nvg_as *as);   /* the structure's own storage */
/* bind this to [[buffer(n)]] (nvg_compute_set_buffer, the render encoder's): a primitive structure's one-instance top-level
 * wrapper (Vulkan's ray queries take a top-level structure; Metal's intersect() takes either), an instance one's storage */
const struct nvg_buffer *nvg_as_query_storage(const struct nvg_as *as);
/* for a structure known to be primitive before its first build: allocates the wrapper, so that the query address is
 * already final (an argument buffer may be written before the build) */
int nvg_as_prepare_primitive(struct nvg_device *d, struct nvg_as *as);
VkDeviceAddress nvg_as_query_address(const struct nvg_as *as);     /* its address: what an argument buffer holds */
VkAccelerationStructureKHR nvg_as_handle(const struct nvg_as *as); /* VK_NULL_HANDLE until the first build or copy */
uint32_t nvg_as_type(const struct nvg_as *as);                      /* 0 not built yet, else NVG_AS_PRIMITIVE / NVG_AS_INSTANCE */
nvg_rid nvg_as_rid(const struct nvg_as *as);                        /* the storage's resource id (useResource, argument buffers) */

/* Acceleration structure command encoder (MTLAccelerationStructureCommandEncoder). Each call is a barrier point of its
 * own. A refused call records the reason in the command buffer (nvg_cmd_error) and returns -1. */
int nvg_as_build(struct nvg_cmd *c, struct nvg_as *dst, const struct nvg_as_desc *desc, const struct nvg_buffer *scratch, uint64_t scratch_offset);
/* refit: src was built with NVG_AS_USAGE_REFIT; dst NULL = in place */
int nvg_as_refit(struct nvg_cmd *c, struct nvg_as *src, const struct nvg_as_desc *desc, struct nvg_as *dst,
                 const struct nvg_buffer *scratch, uint64_t scratch_offset);
int nvg_as_copy(struct nvg_cmd *c, struct nvg_as *src, struct nvg_as *dst);
int nvg_as_compact(struct nvg_cmd *c, struct nvg_as *src, struct nvg_as *dst);   /* copyAndCompactAccelerationStructure:... */
/* writeCompactedAccelerationStructureSize:toBuffer:offset: a uint32 (offset a multiple of 4) */
int nvg_as_write_compacted_size(struct nvg_cmd *c, struct nvg_as *as, const struct nvg_buffer *dst, uint64_t offset);
/* useResource:usage: of a structure on a compute encoder or render encoder that does not bind it: the hazard use */
int nvg_as_use(struct nvg_cmd *c, struct nvg_as *as);

/* ---- pure helpers (host-tested without a device) -------------------------------------------------------------------- */
/* Metal's packed 4x3 (column-major 12 floats, or row-major 3x4 when row_major) to Vulkan's 3x4 row-major */
void nvg_as_convert_matrix(const float *metal12, uint32_t row_major, float *vk12);
size_t nvg_as_instance_size(uint32_t type);   /* 0 for a type that is refused */
#endif
