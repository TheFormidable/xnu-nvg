/* SPDX-License-Identifier: GPL-3.0-only */
/* nvg-core device layer (NVGMetal M3): what the Objective-C frontal's MTLDevice, MTLBuffer, MTLComputePipelineState,
 * MTLComputeCommandEncoder and MTLBlitCommandEncoder call, in C, over the proprietary driver's Vulkan with no loader.
 * Design: 2508c38b:docs/historico/diseno/02-modelo-ejecucion.md (§3 binding ABI, §4 queues, §5 hazards, §6 memory).
 *
 *  - Device: one VkInstance and VkDevice from the runtime's vkGetInstanceProcAddr (nvg_runtime_vk), one physical queue
 *    (nvg_pq). Required, else refused with the reason: Vulkan 1.3, timelineSemaphore, synchronization2,
 *    bufferDeviceAddress, shaderInt64. Enabled when the driver offers them: VK_KHR_pipeline_binary (S3 pipelines),
 *    VK_KHR_external_memory_fd and VK_KHR_external_semaphore_fd (IOSurface and NVGAccelerator holds). Nothing is
 *    emulated: a missing capability is reported, the caller decides what Metal feature it removes.
 *  - Buffers: MTLStorageModeShared/Managed in host-visible coherent memory (cached when the driver has it), Private
 *    in device-local memory; every buffer has its device address (Metal's gpuAddress) and is suballocated by
 *    nvg_alloc. A destroyed buffer is released only after every command buffer submitted before it completed.
 *  - Kernels: Binding ABI v2 for buffers (nvg_binding_abi.h): set 0 binding 640 is the address table, a uniform
 *    buffer (dynamic) with the u64 address of [[buffer(n)]] at n; 48 bytes of push constants carry the dispatch region
 *    (air2nvvm: threads_per_grid 0-2, thread_base 3-5, threadgroup_base 6-8, threadgroups_per_grid 9-11). The table
 *    and setBytes data live in per-command-buffer upload chunks (host-visible, returned when the command buffer
 *    completes), one descriptor set per chunk, so a dispatch costs a dynamic offset, not a descriptor write.
 *  - dispatchThreads with a grid that is not a multiple of the threadgroup: Metal runs partial threadgroups at the
 *    edges. The grid is split into up to 8 regions (full and edge part per dimension); an edge region runs a pipeline
 *    variant whose local size is the edge's, built on first need by the caller's build callback (the local size is
 *    compiled into the NVuc). Every thread sees Metal's values: its position, its threadgroup's real size.
 *  - Hazards: each dispatch and blit is a barrier point of the command buffer's local tracker (nvg_hz). Buffers bound
 *    to a kernel count as read and written (the table does not say which a kernel touches): a serial compute encoder's
 *    rule, each dispatch sees the previous ones' writes.
 *
 * Thread safety: the device's calls may come from any thread; one command buffer's encoding from one thread at a time
 * (Metal's rule). */
#ifndef NVG_DEVICE_H
#define NVG_DEVICE_H
#include <stddef.h>
#include <stdint.h>
#include <vulkan/vulkan_core.h>
#include "nvg_exec.h"
#include "nvg_queue.h"

struct nvg_device;

#define NVG_DEV_EXPORTABLE_TIMELINE 0x1u   /* physical timeline exportable as an fd (NVGAccelerator holds) */
#define NVG_DEV_PROBE               0x4u   /* layout oracles only (pb47/pb48): also enable tessellationShader and VK_EXT_mutable_descriptor_type when present; NVGMetal never sets it */
#define NVG_DEV_RAY_TRACING         0x2u   /* enable VK_KHR_acceleration_structure + VK_KHR_ray_query when the driver has them (nvg_rt.h) */
#define NVG_DEV_GAME                0x8u   /* the process is a game (Info.plist): with NVG_GAME_GPU_PRIORITY=1 its queue asks for high priority (nvg_game_priority.h) */
struct nvg_device_info {
    PFN_vkGetInstanceProcAddr gipa;   /* the driver's, from nvg_runtime_vk (no loader) */
    uint32_t require_vendor;          /* 0x10de in NVGMetal; 0 accepts any (host tests on a CPU implementation) */
    uint32_t flags;                   /* NVG_DEV_* */
    const char *app;                  /* VkApplicationInfo name */
    /* NGX (MetalFX -> DLSS, nvg_ngx.h): the device extensions NGX asks for (its RequiredExtensions). All of them are
     * enabled when the driver has all of them (caps.ngx = 1), none otherwise. NULL/0 for a device without NGX. */
    const char *const *ngx_exts;
    uint32_t n_ngx_exts;
};
/* NULL on failure, with the reason in why (always written, NUL-terminated). */
struct nvg_device *nvg_device_create(const struct nvg_device_info *info, char *why, size_t why_len);
/* B5 (nvg_recover_wanted: on by default, NVG_RECOVER=0 turns it off): after a device loss, a new VkDevice with every buffer, kernel and package object made again in place
 * (same GPU addresses with capture replay; host-visible memory at the app's old CPU address through cpu_rebind when
 * set). The caller keeps other threads out of the device meanwhile; every command buffer must be committed (a
 * recording one: -1, try again later). 0 rebuilt, 1 nothing to do (not lost), -1 not possible (why: the device stays
 * lost as before). */
/* B5: 1 while the device is lost (a fault ended it: every command buffer completes in error until a rebuild) */
int nvg_device_lost(struct nvg_device *d);
/* B5: the device counts as lost (a step after nvg_device_rebuild that cannot follow it: the device is not usable) */
void nvg_device_mark_lost(struct nvg_device *d);
int nvg_device_rebuild(struct nvg_device *d, char *why, size_t why_len);
/* without touching anything: 0 when a rebuild would be tried after a loss now, -1 with what would refuse it (recovery off,
 * a package's state that cannot be made again: why). A command buffer being recorded does not count: it passes. */
int nvg_device_rebuild_check(struct nvg_device *d, char *why, size_t why_len);
void nvg_device_set_cpu_rebind(struct nvg_device *d, int (*fn)(uint64_t old, uint64_t now, uint64_t bytes));
/* with cpu_rebind: hold keeps a freed mapping's CPU range for the app until the rebind (without it the range is a hole
 * that the new device's mappings or another thread can take: the rebind then fails and the app's pointer is stale);
 * unbind ends the alias a rebind left when its memory is freed. Either NULL: as before them. */
void nvg_device_set_cpu_hold(struct nvg_device *d, int (*hold)(uint64_t old, uint64_t bytes, int alias),
                             int (*unbind)(uint64_t old, uint64_t bytes));
/* dup and close of the ICD's memory descriptors (a facade keeps them in its own table); NULL: libc's */
void nvg_device_set_fd_ops(struct nvg_device *d, int (*dup_fn)(int fd), int (*close_fn)(int fd));
uint32_t nvg_device_generation(const struct nvg_device *d);
/* Waits for the GPU, then frees everything. Buffers, kernels and command buffers must be gone. */
void nvg_device_destroy(struct nvg_device *d);

struct nvg_device_caps {
    VkPhysicalDeviceProperties props;
    uint64_t device_local_bytes, host_visible_bytes;
    uint32_t pipeline_binary, external_memory_fd, external_semaphore_fd;
    uint32_t sparse, sparse_3d;                   /* placement sparse resources (nvg_psparse.h) */
    uint32_t max_threads_per_group;               /* maxComputeWorkGroupInvocations */
    uint32_t max_group_size[3];
    uint32_t max_group_count[3];       /* maxComputeWorkGroupCount: a larger dispatch is cut in slices (65535 in y and z on NVIDIA) */
    uint32_t max_threadgroup_memory;              /* maxComputeSharedMemorySize */
    /* optional, enabled when the driver has them (the frontal announces only what is here) */
    uint32_t sampler_anisotropy, image_cube_array, texture_bc;
    uint32_t storage_read_without_format, storage_write_without_format, storage_multisample;
    uint32_t mirror_clamp_to_edge, filter_minmax;
    uint32_t vertex_divisor;                      /* 0 none, 1 VK_KHR_vertex_attribute_divisor, 2 the EXT */
    uint32_t vertex_divisor_zero;                 /* vertexAttributeInstanceRateZeroDivisor */
    uint32_t external_memory_host;                /* VK_EXT_external_memory_host */
    uint64_t host_pointer_alignment;              /* minImportedHostPointerAlignment (0 without it) */
    uint32_t drm_format_modifier;                 /* VK_EXT_image_drm_format_modifier */
    uint32_t pageable;                            /* VK_EXT_pageable_device_local_memory + memory_priority enabled: the driver pages device-local memory itself */
    uint32_t memory_budget;                       /* VK_EXT_memory_budget enabled: the soft VRAM gate has figures to go by */
    uint32_t calibrated_timestamps;               /* 0 none, 1 VK_KHR_calibrated_timestamps, 2 the EXT */
    uint32_t independent_blend, dual_src_blend, fill_mode_non_solid, depth_clamp, depth_bias_clamp, alpha_to_one;
    uint32_t depth_bounds;
    uint32_t multi_viewport, draw_indirect_first_instance, multi_draw_indirect;
    uint32_t occlusion_query_precise;
    uint32_t dgc;                                 /* NVG_DEV_PROBE only: VK_EXT_device_generated_commands enabled (ICB by GPU oracle, pb54) */
    uint32_t tessellation, mutable_descriptors;   /* NVG_DEV_PROBE (or NVG_TEXEL_BUFFER=1 for the second): enabled features (tessellationShader, VK_EXT_mutable_descriptor_type) */
    uint32_t tess_layout;              /* NVG_TESSELLATION=1 and the device has tessellationShader: the graphics layout carries the control and evaluation stages (rules for its fingerprint come from pb50) */
    uint32_t sample_locations;         /* VK_EXT_sample_locations enabled: its sampleLocationSampleCounts (0 without it) */
    uint32_t fs_interlock;             /* VK_EXT_fragment_shader_interlock enabled (fragmentShaderPixelInterlock): raster order groups */
    uint32_t barycentrics;             /* VK_KHR_fragment_shader_barycentric enabled (fragmentShaderBarycentric) */
    uint32_t multiview;                /* multiview enabled: maxMultiviewViewCount (0: none), Metal's vertex amplification */
    uint32_t mesh_layout;              /* NVG_MESH=1 and the device took VK_EXT_mesh_shader (meshShader): set 0 and the push range carry the mesh stage
                                          (Metal 3 mesh pipelines: mesh + fragment); the layout's fingerprint changes, so opt-in until a K1 measures it */
    uint32_t max_mesh_invocations;     /* maxMeshWorkGroupInvocations (0 without mesh_layout) */
    uint32_t max_mesh_groups[3];       /* maxMeshWorkGroupCount */
    int task_stage;                    /* the task stage too (taskShader): Metal's object functions, the object layout */
    uint32_t max_task_invocations;     /* maxTaskWorkGroupInvocations (object functions) */
    uint32_t max_task_groups[3];       /* maxTaskWorkGroupCount */
    uint32_t max_task_shared;          /* maxTaskSharedMemorySize (object threadgroup memory) */
    uint32_t texel_buffers;            /* NVG_TEXEL_BUFFER=1 and the device took VK_EXT_mutable_descriptor_type: MTLTextureTypeTextureBuffer works (set 0's texture and storage bands take texel buffer views too) */
    uint32_t dyn_fill_clamp;           /* PA8: VK_EXT_extended_dynamic_state3 polygon mode + depth clamp enable: fill/clip are not pipeline variants */
    uint32_t fetch_local;              /* NVG_FETCH_LOCAL=1 and the device took the feedback loop layout, its dynamic state and dynamic_rendering_local_read:
                                          [[color(n)]] reads the attachment itself (nvg_render.c fetch_prepare), no copies */
    uint32_t fragment_stores, vertex_stores;      /* fragment/vertexPipelineStoresAndAtomics (write textures, buffers) */
    uint32_t queue_family;                        /* the family of the one queue (graphics and compute) */
    uint32_t global_priority;                     /* M33: VK_QUEUE_GLOBAL_PRIORITY_*_KHR granted to the queue, 0 the default */
    /* VkPhysicalDeviceVulkan12Properties: the update-after-bind limits per stage (the heap's counts fit in them) */
    uint32_t uab_sampled_images, uab_storage_images, uab_samplers, uab_resources;
    /* what one MTLBuffer can be (nvg_caps_max_buffer_length): VkPhysicalDeviceVulkan13Properties.maxBufferSize,
     * VkPhysicalDeviceVulkan11Properties.maxMemoryAllocationSize and the heaps of the Private and Shared buffer types */
    uint64_t max_buffer_size, max_allocation_size, private_heap_bytes, shared_heap_bytes;
    uint32_t sm_count;                 /* VK_NV_shader_sm_builtins shaderSMCount; 0 when the driver does not say */
    /* the card's compute capability as the driver gives it (VK_NV_cuda_kernel_launch's properties, read with the extension
     * listed, not enabled): what the shader compiler targets (nvg_shader_set_arch); 0.0 when the driver does not say */
    uint32_t cc_major, cc_minor;
    /* ray tracing (nvg_rt.h): 1 only when NVG_DEV_RAY_TRACING was asked and the device enabled VK_KHR_acceleration_structure,
     * VK_KHR_ray_query and VK_KHR_deferred_host_operations with their features. Off by default: the proprietary driver
     * loads its CUDA module when a device enables them, which a WindowServer or a game without ray tracing must not pay. */
    uint32_t accel_struct, ray_query;
    uint32_t ngx;                                 /* every extension of info->ngx_exts is enabled */
    uint32_t as_scratch_align;                    /* minAccelerationStructureScratchOffsetAlignment */
    uint32_t as_max_geometries;                   /* maxGeometryCount, clamped to 32 bits */
    uint64_t as_max_primitives, as_max_instances; /* maxPrimitiveCount, maxInstanceCount */
};
const struct nvg_device_caps *nvg_device_caps(const struct nvg_device *d);
VkInstance nvg_device_instance(const struct nvg_device *d);
VkPhysicalDevice nvg_device_physical(const struct nvg_device *d);
VkDevice nvg_device_vk(const struct nvg_device *d);
PFN_vkGetDeviceProcAddr nvg_device_gdpa(const struct nvg_device *d);
struct nvg_pq *nvg_device_queue(struct nvg_device *d);
/* Releases what waited for the GPU (destroyed buffers, returned chunks). Done by the device's own calls too. */
void nvg_device_collect(struct nvg_device *d);
/* VRAM refused something: collect what is dead, give the allocator's kept empty blocks back and read the RM's figures
 * again. Returns how many kept blocks went back (the caller retries in VRAM, then in system memory). */
uint32_t nvg_dev_make_room(struct nvg_device *d);
/* The working set to advertise (recommendedMaxWorkingSetSize): the driver's own budget for the device-local heap now,
 * as the driver gives it (nvg_memmgr.h). */
uint64_t nvg_device_working_set(struct nvg_device *d);

/* ---- buffers ----------------------------------------------------------------------------------------------------- */
enum nvg_storage { NVG_STORAGE_SHARED = 0, NVG_STORAGE_MANAGED = 1, NVG_STORAGE_PRIVATE = 2 };   /* MTLStorageMode */
#include "nvg_psparse.h"
struct nvg_buffer {
    nvg_rid rid;
    VkBuffer buffer;
    VkDeviceAddress address;      /* gpuAddress */
    void *contents;               /* NULL for Private */
    uint64_t length;
    uint32_t storage;
    struct nvg_allocation al;
    uint32_t foreign;             /* on memory that is not its own (its release leaves it): NVG_BUF_IMPORT or NVG_BUF_PLACED */
    uint32_t accel;               /* the storage of an acceleration structure (nvg_rt.h): shaders read it with AS read access */
    uint64_t capture;             /* B5: opaque capture address (recover mode), to make it again at `address` */
    uint32_t reg;                 /* index in the device's buffer list */
    uint32_t address_named;       /* B5: somebody keeps `address` (the app's gpuAddress, an argument buffer, an indirect
                                   * command buffer): a rebuild may not move it (nvg_buffer_name_address) */
    struct nvg_psparse *sp;       /* placement sparse (nvg_psparse.h): no memory of its own, tiles mapped by the app */
};
int nvg_buffer_create_sparse(struct nvg_device *d, uint64_t length, struct nvg_buffer **out);
/* the buffer's GPU address is about to be kept somewhere a rebuild cannot reach */
static inline void nvg_buffer_name_address(const struct nvg_buffer *b) { if (b && !b->address_named) ((struct nvg_buffer *)(uintptr_t)b)->address_named = 1; }
/* length > 0. Shared and Managed contents start zeroed (the range may be reused within the process); Private contents
 * are undefined, as in Metal, never another process's. 0, or a VkResult (< 0) from the driver, or -1 for a bad
 * argument. Managed is placed as Shared (coherent): didModifyRange and synchronizeResource have nothing to copy. */
int nvg_buffer_create(struct nvg_device *d, uint64_t length, uint32_t storage, struct nvg_buffer **out);
int nvg_buffer_create_staging(struct nvg_device *d, uint64_t length, struct nvg_buffer **out);   /* shared, not zeroed */
/* struct nvg_buffer.foreign. Whose memory a buffer is on is said when it is made and never read off the handle later:
 * after a rebuild (B5) the driver gives out again the handle values of the device that is gone, so a value tells nothing. */
#define NVG_BUF_IMPORT 1u   /* a VkDeviceMemory its package imported (an IOSurface plane, host pages): al.memory is that handle,
                             * and after a rebuild its owner makes the buffer again */
#define NVG_BUF_PLACED 2u   /* a range of the device's own memory its caller placed it on (nvg_buffer_create_on_memory: a heap's):
                             * al.memory is that memory's key, and the device makes the buffer again */
/* A buffer on a range of the device's memory the caller keeps (a heap's): memory is the al.memory of that allocation,
 * bound at offset, contents = map (NULL when the caller has no CPU mapping). Not zeroed. Its release never frees the
 * memory: the caller keeps it until the buffer is destroyed and the GPU is done with it (nvg_dev_defer_fn). Same returns. */
int nvg_buffer_create_on_memory(struct nvg_device *d, VkDeviceMemory memory, uint64_t offset, uint64_t length,
                                uint32_t storage, void *map, struct nvg_buffer **out);
void nvg_buffer_destroy(struct nvg_device *d, struct nvg_buffer *b);
/* What a buffer of this length takes in memory, as the driver says (heapBufferSizeAndAlignWithLength). */
int nvg_buffer_requirements(struct nvg_device *d, uint64_t length, uint64_t *size, uint64_t *align);
struct nvg_buffer_stats { uint64_t live, parked, bytes; };
struct nvg_buffer_stats nvg_buffer_stats(struct nvg_device *d);
/* the bytes of every resource the device holds now (MTLDevice.currentAllocatedSize) */
uint64_t nvg_device_allocated(struct nvg_device *d);
/* the allocator's figures: small resources share driver allocations (blocks), so the driver and its resource manager
 * see few memory objects however many textures and buffers the app makes */
struct nvg_alloc_stats nvg_device_alloc_stats(struct nvg_device *d);

/* ---- kernels ----------------------------------------------------------------------------------------------------- */
/* Builds the kernel's pipeline for a local size and the threadgroup memory lengths set per [[threadgroup(n)]] index
 * (setThreadgroupMemoryLength, 0 where unset; air2nvvm --tg-len), against the device's compute layout
 * (nvg_device_compute_layout). NVGMetal: nvg_shader_compute_pipeline (AIR -> NVVM -> S3). Returns a VkResult. */
#define NVG_TG_SLOTS 31u
typedef VkResult (*nvg_kernel_build_fn)(void *ctx, VkPipelineLayout layout, const uint32_t local[3],
                                       const uint32_t tg_len[NVG_TG_SLOTS], VkPipeline *out);
/* The fixed pipeline layouts (integrator's; measured on the GPU per layout by the AIR -> NVVM thread, whose rules are
 * tied to each layout's fingerprint). One argument set per stage, always with every band of nvg_binding_abi.h, one
 * binding per index, whatever the shader uses:
 *   textures 32+n (n < 128) SAMPLED_IMAGE, samplers 160+n (n < 32) SAMPLER, storage textures 480+n (n < 128)
 *   STORAGE_IMAGE, 640 UNIFORM_BUFFER_DYNAMIC (the u64 address table of [[buffer(n)]], 256 bytes); no flags.
 *   compute:  set 0 (COMPUTE), push 48 bytes COMPUTE
 *   graphics: set 0 = vertex (VERTEX), set 1 = fragment (FRAGMENT), push 48 bytes VERTEX|FRAGMENT
 * The [[buffer(n)]] bindings 0..31 are not in the layout: air2nvvm passes every buffer through the table (native
 * storage buffers gave Xid).
 * Set 2 is the heap of argument buffers (nvg_binding_abi.h NVG_HEAP_*), shared by both layouts, stageFlags
 * COMPUTE|VERTEX|FRAGMENT, flags UPDATE_AFTER_BIND | PARTIALLY_BOUND on every binding, layout flag
 * UPDATE_AFTER_BIND_POOL: 0 SAMPLED_IMAGE[131072], 1 SAMPLER[2048], 2 STORAGE_IMAGE[131072],
 * 3 UNIFORM_TEXEL_BUFFER[131072], 4 STORAGE_TEXEL_BUFFER[131072]. Index 0 of each array (NVG_HEAP_NULL_INDEX) is
 * "no resource": the heap's owner writes a valid null descriptor there and never gives it to a resource.
 *   compute:  { set 0 (COMPUTE), set 1 empty, set 2 heap }, push 48 bytes COMPUTE
 *   graphics: { set 0 = vertex (VERTEX), set 1 = fragment (FRAGMENT), set 2 heap }, push 48 bytes VERTEX|FRAGMENT */
#define NVG_ARGS_BINDINGS (128u + 32u + 128u + 1u)
#define NVG_HEAP_BINDINGS 5u
#define NVG_PIPELINE_SETS 3u
/* NVG_LAYOUT_OBJECT: Metal's object function (M11), set 3 of the object layout; its set layout exists only with the mesh stage */
enum { NVG_LAYOUT_COMPUTE = 0, NVG_LAYOUT_VERTEX = 1, NVG_LAYOUT_FRAGMENT = 2, NVG_LAYOUT_OBJECT = 3, NVG_LAYOUT_STAGES = 4 };
/* The create infos of the three sets are given so the caller can hash them (nvg_s3_layout_id(3, sets, 1, push)). */
VkPipelineLayout nvg_device_compute_layout(const struct nvg_device *d, const VkDescriptorSetLayoutCreateInfo *sets[NVG_PIPELINE_SETS],
                                           const VkPushConstantRange **push);
VkPipelineLayout nvg_device_graphics_layout(const struct nvg_device *d, const VkDescriptorSetLayoutCreateInfo *sets[NVG_PIPELINE_SETS],
                                            const VkPushConstantRange **push);
/* Object functions (M11; only with the mesh stage, else VK_NULL_HANDLE): { set 0 = vertex/mesh, set 1 = fragment,
 * set 2 heap (not visible to the object stage: no argument buffers there yet), set 3 = object (TASK, the bands of set 0) },
 * push as graphics and the task stage. Only pipelines with an object stage use it;
 * the record words of set 3 are measured by oracle otask (pb oracle). */
VkPipelineLayout nvg_device_object_layout(const struct nvg_device *d, const VkDescriptorSetLayoutCreateInfo *sets[4],
                                          const VkPushConstantRange **push);
/* the heap's set layout (set 2), for the package that owns the heap's pool and set */
VkDescriptorSetLayout nvg_device_heap_layout(const struct nvg_device *d);
/* the argument set layout of a stage (NVG_LAYOUT_*), for the packages that allocate their own sets */
VkDescriptorSetLayout nvg_device_set_layout(const struct nvg_device *d, int stage);
struct nvg_kernel;
/* local: the kernel's threadgroup size (maxTotalThreadsPerThreadgroup's shape for dispatches that give one; Metal
 * gives the size per dispatch, so the size of the first dispatch builds the first variant). The build callback and
 * ctx stay the caller's until nvg_kernel_destroy. Returns NULL on no memory. */
struct nvg_kernel *nvg_kernel_create(struct nvg_device *d, nvg_kernel_build_fn build, void *ctx, uint32_t static_tg_bytes);
/* waits for no GPU work: pipelines are destroyed after the command buffers using them completed */
void nvg_kernel_destroy(struct nvg_device *d, struct nvg_kernel *k);
/* Builds (or finds) the variant for this size now, e.g. for newComputePipelineState to fail early. tg_len: NULL for
 * none. VK_ERROR_FEATURE_NOT_PRESENT when the size or the threadgroup memory exceeds the device's limits. */
VkResult nvg_kernel_variant(struct nvg_kernel *k, const uint32_t local[3], const uint32_t *tg_len, VkPipeline *out);
unsigned nvg_kernel_variant_count(const struct nvg_kernel *k);
/* The kernel the render encoder dispatches to add a visibility offset used more than once in a pass when the result
 * buffer is Private (nvg_vis_sum: buffer 0 the query results, 1 the result buffer, 2 the groups; one thread per group).
 * The caller keeps it until the device is destroyed; NULL leaves that case refused. */
void nvg_device_set_vis_sum_kernel(struct nvg_device *d, struct nvg_kernel *k);
/* nvg_icb_gather (metal/shader/builtin, M12 phase 2): the kernel executions of GPU-encoded ICBs need; NULL refuses them */
void nvg_device_set_icb_gather_kernel(struct nvg_device *d, struct nvg_kernel *k);
void nvg_device_set_icb_gather_compute_kernel(struct nvg_device *d, struct nvg_kernel *k);

/* ---- regions of a dispatch ----------------------------------------------------------------------------------------- */
struct nvg_region {
    uint32_t local[3];            /* the threadgroup size of this region */
    uint32_t groups[3];           /* threadgroups in this region */
    uint32_t thread_base[3];      /* first thread position of the region */
    uint32_t group_base[3];       /* first threadgroup position of the region */
};
/* Splits threads (the grid) by tg into at most 8 regions; returns their count (0 for an empty grid). */
unsigned nvg_dispatch_regions(const uint32_t threads[3], const uint32_t tg[3], struct nvg_region out[8]);
/* The 12 push words of a region (air2nvvm's layout). groups_total: the dispatch's threadgroups per grid. */
void nvg_dispatch_push(const struct nvg_region *r, const uint32_t threads[3], const uint32_t groups_total[3], uint32_t words[12]);

/* ---- command buffers and encoders ---------------------------------------------------------------------------------- */
struct nvg_cmd;
/* A command buffer of the logical queue with the device's per-command-buffer state. NULL on failure. */
struct nvg_cmd *nvg_cmd_create(struct nvg_device *d, struct nvg_cq *cq);
struct nvg_cb *nvg_cmd_cb(struct nvg_cmd *c);
/* The caller's reference ends; chunks go back when the command buffer completed (or now, if it was never committed). */
void nvg_cmd_release(struct nvg_cmd *c);
/* The frontal's -commit calls this right before nvg_cb_commit: every hook a package queued with nvg_cmd_on_commit
 * runs in order (encoding is over). 0, or -1 when one failed (the command buffer then carries the error). */
int nvg_cmd_commit_hooks(struct nvg_cmd *c);

/* compute encoder: state lives in the command buffer until nvg_compute_end */
int nvg_compute_begin(struct nvg_cmd *c);
void nvg_compute_set_kernel(struct nvg_cmd *c, struct nvg_kernel *k);
void nvg_compute_set_buffer(struct nvg_cmd *c, uint32_t index, const struct nvg_buffer *b, uint64_t offset);
void nvg_compute_set_offset(struct nvg_cmd *c, uint32_t index, uint64_t offset);
/* setBytes: copied now into the command buffer's upload memory (at most 4096 bytes, Metal's limit) */
int nvg_compute_set_bytes(struct nvg_cmd *c, uint32_t index, const void *data, size_t len);
/* setThreadgroupMemoryLength: the length of [[threadgroup(index)]] (rounded up to 16, Metal's rule) */
void nvg_compute_set_threadgroup_bytes(struct nvg_cmd *c, uint32_t index, uint32_t len);
/* dispatchThreadgroups (uniform) and dispatchThreads (with edges). -1: no kernel, a bad size, or an error recorded
 * in the command buffer (nvg_cmd_error). */
int nvg_compute_dispatch_groups(struct nvg_cmd *c, const uint32_t groups[3], const uint32_t tg[3]);
int nvg_compute_dispatch_threads(struct nvg_cmd *c, const uint32_t threads[3], const uint32_t tg[3]);
/* one of NVGMetal's own kernels, buffer i = bufs[i], outside any compute encoder (between render segments included):
 * the command's compute state is put back after; full adds a barrier from every earlier write. 0 or -1 */
int nvg_cmd_builtin_dispatch(struct nvg_cmd *c, struct nvg_kernel *k, const struct nvg_buffer *const *bufs, uint32_t nbuf,
                             const uint32_t threads[3], const uint32_t tg[3], int full);
void nvg_compute_end(struct nvg_cmd *c);

/* blit encoder: each call is a barrier point of its own */
int nvg_blit_copy_buffer(struct nvg_cmd *c, const struct nvg_buffer *src, uint64_t src_off, const struct nvg_buffer *dst,
                         uint64_t dst_off, uint64_t size);
/* fillBuffer:range:value:  offset and size multiples of 4 (Metal's rule on macOS) */
int nvg_blit_fill_buffer(struct nvg_cmd *c, const struct nvg_buffer *dst, uint64_t off, uint64_t size, uint8_t value);

/* The first error recorded while encoding (a VkResult, or -1 for a refused use), 0 when none. A command buffer with an
 * error is still committed by the frontal, which then reports MTLCommandBufferStatusError with it. */
int nvg_cmd_error(const struct nvg_cmd *c);
const char *nvg_cmd_error_text(const struct nvg_cmd *c);
/* the caller could not record something the draws and dispatches after it need: they are not recorded (as after the
 * core's own failures) and why is the command buffer's error */
void nvg_cmd_abandon(struct nvg_cmd *c, const char *why);

#endif
