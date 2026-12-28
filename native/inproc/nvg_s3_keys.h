/* SPDX-License-Identifier: GPL-3.0-only
 *
 * S3 keys (design metal/docs/03 §5, option (a) "donante", pending Isaac's decision): the driver takes a pipeline binary
 * only with a key it made itself (pb7 w3, pb11), but one such key per stage slot carries any content (pb13 k1/k2),
 * across processes, and several binaries may share it (pb18). So a device needs three keys, once: this module gets
 * them by compiling three trivial shaders (nvg_s3_donor_spv.h: compute, vertex, fragment) with CAPTURE_DATA and
 * exporting their binaries. The donors' code never runs and nothing of it is kept but the 20-byte keys. That is the
 * only SPIR-V the S3 path hands the driver, once per device (or never, with a saved key file whose global key still
 * matches); every shader the application asks for reaches the driver as nvg_s3_blob's NVuc.
 *
 * The keys are filed by their slot (bytes 16-19: 0 vertex, 1 fragment, 5 compute) and checked against it, since the
 * driver uses the slot unchecked as an index (pb11, eglcore +0xd46d3e). A saved file is tied to the driver's global
 * key (vkGetPipelineKeyKHR with no create info: 8 bytes on 620.70.06, pb11), so a driver update makes it stale and the
 * keys are donated again. Whether keys survive a reboot is not known yet (pb19).
 *
 * Mesh (pb31: a mesh stage's binary carries slot 7, its fragment's slot 1): a fourth key, donated only with a mesh
 * template (nvg_s3_keys_donate_like with a mesh+fragment gtmpl, the device having enabled meshShader); a struct or
 * file without one holds it all zero, and nvg_s3_keys_for answers NULL for it.
 *
 * Task (pb35 ctask: a task+mesh+fragment pipeline's binaries carry slots 6, 7 and 1): a fifth key, donated only with a
 * task+mesh+fragment template (the task and mesh donors and the fragment), which also files that pipeline's mesh key
 * in NVG_S3_KEY_MESH; absent, it is all zero as the mesh key. */
#ifndef NVG_S3_KEYS_H
#define NVG_S3_KEYS_H
#define VK_NO_PROTOTYPES
#include <vulkan/vulkan.h>
#include <stddef.h>
#include <stdint.h>
#include "nvg_s3_blob.h"

#define NVG_S3_KEYS_GLOBAL_MAX 32u

enum nvg_s3_key_index { NVG_S3_KEY_VERTEX = 0, NVG_S3_KEY_FRAGMENT = 1, NVG_S3_KEY_COMPUTE = 2, NVG_S3_KEY_MESH = 3, NVG_S3_KEY_TASK = 4,
                        NVG_S3_KEY_COUNT = 5 };

struct nvg_s3_keys {
    uint32_t global_size;
    uint8_t global[NVG_S3_KEYS_GLOBAL_MAX];
    uint8_t key[NVG_S3_KEY_COUNT][NVG_S3_KEY_SIZE];
};

enum nvg_s3_keys_status {
    NVG_S3_KEYS_OK = 0,
    NVG_S3_KEYS_NO_EXTENSION = 1,   /* a VK_KHR_pipeline_binary entry point is missing on this device */
    NVG_S3_KEYS_DRIVER = 2,         /* a create or export call failed: *vk_result holds its VkResult */
    NVG_S3_KEYS_SHAPE = 3,          /* a donated key is not 20 bytes, or its slot is not the stage's */
    NVG_S3_KEYS_STALE = 4,          /* a saved file of another global key (another driver) */
    NVG_S3_KEYS_BAD_FILE = 5,       /* not a key file, or a short one */
};

/* The NVG_S3_KEY_* index of an NVG_S3_STAGE_*, or -1. */
int nvg_s3_keys_index(int stage);
/* 1 when k holds key i (a donated or parsed key carries its stage's slot; an absent one is all zero) */
int nvg_s3_keys_has(const struct nvg_s3_keys *k, int i);

/* The driver's global key for this device. */
int nvg_s3_keys_global(VkDevice dev, PFN_vkGetDeviceProcAddr gdpa, struct nvg_s3_keys *k, VkResult *vk_result);

/* Global key, then one compute and one vertex+fragment pipeline from the donor shaders (one R32_UINT colour
 * attachment, empty layout), each with CAPTURE_DATA; their binaries exported, their keys filed by slot; everything
 * created here is destroyed before returning. The device must have enabled VK_KHR_pipeline_binary. */
int nvg_s3_keys_donate(VkDevice dev, PFN_vkGetDeviceProcAddr gdpa, struct nvg_s3_keys *k, VkResult *vk_result);

/* pb19: a donor key is refused (VK_PIPELINE_COMPILE_REQUIRED at pipeline creation) for a pipeline whose create info
 * differs from the donor's: the key follows the pipeline layout (and, for graphics, likely the fixed state), not the
 * shader (pb13 k1/k2 shared keys between kernels of one layout). So donate per create-info shape: the template's
 * layout and state with the donor shaders in place of its stages (a gtmpl's pNext, VkPipelineRenderingCreateInfo for
 * dynamic rendering, is kept behind the capture flags; ctmpl: the compute key; gtmpl, vertex+fragment only:
 * those two keys; a mesh+fragment gtmpl: the mesh and fragment keys, with the mesh donor; a task+mesh+fragment gtmpl:
 * the task, mesh and fragment keys, with the task and mesh donors). Other keys in *k are kept. */
int nvg_s3_keys_donate_like(VkDevice dev, PFN_vkGetDeviceProcAddr gdpa, const VkComputePipelineCreateInfo *ctmpl,
                            const VkGraphicsPipelineCreateInfo *gtmpl, struct nvg_s3_keys *k, VkResult *vk_result);

/* Research form (pb21): nvg_s3_keys_donate_like with other shaders than the built-in donors (NULL: the donor); with a
 * mesh gtmpl, vs is the mesh shader (with a task gtmpl too: the task stage takes the task donor). */
int nvg_s3_keys_donate_spv(VkDevice dev, PFN_vkGetDeviceProcAddr gdpa, const VkComputePipelineCreateInfo *ctmpl,
                           const VkGraphicsPipelineCreateInfo *gtmpl, const uint32_t *cs, size_t cs_size,
                           const uint32_t *vs, size_t vs_size, const uint32_t *fs, size_t fs_size,
                           struct nvg_s3_keys *k, VkResult *vk_result);

/* A copy of a SPIR-V module with salt as two unused 32-bit constants before its first function (and the 32-bit unsigned
 * type, when it has none). Returns the words it takes (written only when cap is enough), 0 for a module it cannot read.
 * nvgm-c3 (13th K1): pipelines whose binaries share a key run the binary of the first one alive with it, so every
 * distinct binary needs keys of its own; a salted donor gives the driver's key for a module of its own. */
size_t nvg_s3_spv_salt(const uint32_t *in, size_t words, uint64_t salt, uint32_t *out, size_t cap);

/* nvg_s3_keys_donate_like (ctmpl or gtmpl, one of them) with every donor stage salted (nvg_s3_spv_salt); fs, when not
 * NULL, is the fragment to salt in place of the donor (the twin of nvg_s3_twin.c). */
int nvg_s3_keys_donate_salted(VkDevice dev, PFN_vkGetDeviceProcAddr gdpa, const VkComputePipelineCreateInfo *ctmpl,
                              const VkGraphicsPipelineCreateInfo *gtmpl, const uint32_t *fs, size_t fs_size, uint64_t salt,
                              struct nvg_s3_keys *k, VkResult *vk_result);
/* The same with ts, when not NULL, as the task donor to salt in place of the trivial one (task templates only). */
int nvg_s3_keys_donate_salted_task(VkDevice dev, PFN_vkGetDeviceProcAddr gdpa, const VkGraphicsPipelineCreateInfo *gtmpl,
                                   const uint32_t *fs, size_t fs_size, const uint32_t *ts, size_t ts_size, uint64_t salt,
                                   struct nvg_s3_keys *k, VkResult *vk_result);
/* NVGMetal's object-layout task donor (set 3, binding 640 read: the address table), nvg_s3_donor_spv.h */
const uint32_t *nvg_s3_donor_task_table(size_t *size);
/* the built-in vertex donor's SPIR-V (diagnostics: its input interface, to cross with a pipeline's vertex attributes) */
const uint32_t *nvg_s3_donor_vertex(size_t *size);

/* File form: "NVGS3KEY" | u32 3 | u32 global_size | global | 5 x 20-byte keys (vertex, fragment, compute, mesh, task;
 * an absent key all zero). Version 1 (3 keys, no mesh) and 2 (4 keys, no task) files still parse. */
size_t nvg_s3_keys_serialize(const struct nvg_s3_keys *k, uint8_t *out, size_t cap);
/* Reads a file form; with want_global non-NULL, NVG_S3_KEYS_STALE unless its global key is that one. Slots checked. */
int nvg_s3_keys_parse(const uint8_t *p, size_t n, const struct nvg_s3_keys *want_global, struct nvg_s3_keys *k);

/* Tessellation (pb48, pb52): a pipeline of vertex + control + evaluation + fragment shaders. The keys follow what each stage
 * reads of the previous one, so a donation compiles four stages together: the vertex and control stages as the driver's own
 * compiler makes them from SPIR-V (nvg_s3_tess.h: a pass-through vertex stage and the control stage that sets the levels),
 * the evaluation and fragment as twins that read what the real ones read. The vertex and control binaries are the product
 * (the pipeline runs them as exported); of the evaluation and fragment only the keys are used, under which the NVuc of
 * air2nvvm's shaders go. gtmpl is the pipeline's create info with its four stages in that order (its layout, patch list
 * and fixed state kept, its modules ignored). Every stage is salted (nvg_s3_spv_salt). */
struct nvg_s3_tess_donation {
    uint8_t key[4][NVG_S3_KEY_SIZE];   /* vertex (slot 0), control (3), evaluation (4), fragment (1) */
    uint8_t *data[4];                  /* the exported binary of each, malloc'd */
    size_t size[4];
};
int nvg_s3_keys_donate_tess(VkDevice dev, PFN_vkGetDeviceProcAddr gdpa, const VkGraphicsPipelineCreateInfo *gtmpl,
                            const uint32_t *const spv[4], const size_t words[4], uint64_t salt, struct nvg_s3_tess_donation *out,
                            VkResult *vk_result);
void nvg_s3_tess_donation_free(struct nvg_s3_tess_donation *d);

/* The key for an NVG_S3_STAGE_*, or NULL (also for a key k does not hold). */
const uint8_t *nvg_s3_keys_for(const struct nvg_s3_keys *k, int stage);

#endif
