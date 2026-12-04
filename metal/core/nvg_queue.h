/* SPDX-License-Identifier: Apache-2.0 */
/* nvg-core queues and command buffers (NVGMetal M3; design metal/docs/02-modelo-ejecucion.md §4 and §8).
 *
 *  - Physical queue (nvg_pq): one VkQueue of the proprietary driver, with its own timeline semaphore, one submit
 *    thread that batches contiguous submissions into a single vkQueueSubmit2, and one completion thread that waits on
 *    the timeline (vkWaitSemaphores) and runs completion in submission order.
 *  - Logical queue (nvg_cq) = MTLCommandQueue: a timeline semaphore of its own. Command buffers execute in enqueue
 *    order; one committed before an earlier-enqueued one waits for it (Metal's rule), with no CPU wait in the app.
 *  - Command buffer (nvg_cb) = MTLCommandBuffer: a primary VkCommandBuffer from the logical queue's pool, the
 *    MTLCommandBufferStatus states, scheduled/completed handlers, event waits and signals, waitUntilScheduled/Completed.
 *    A command buffer goes back to its pool after it completed AND its owner released it.
 *
 * nvg-core never adds CPU waits of its own: frames in flight are bounded by the app and its drawables. A device loss
 * (VK_ERROR_DEVICE_LOST from submit or wait) completes every pending command buffer with NVG_CB_ERROR; nothing is
 * retried on another path. Vulkan entry points come from the caller (nvg_runtime_vk), never from a loader. */
#ifndef NVG_QUEUE_H
#define NVG_QUEUE_H
#include <stdint.h>
#include <vulkan/vulkan_core.h>
#include "nvg_exec.h"

struct nvg_vk_fns {
    PFN_vkCreateSemaphore CreateSemaphore;
    PFN_vkDestroySemaphore DestroySemaphore;
    PFN_vkGetSemaphoreCounterValue GetSemaphoreCounterValue;
    PFN_vkWaitSemaphores WaitSemaphores;
    PFN_vkQueueSubmit2 QueueSubmit2;
    PFN_vkCreateCommandPool CreateCommandPool;
    PFN_vkDestroyCommandPool DestroyCommandPool;
    PFN_vkAllocateCommandBuffers AllocateCommandBuffers;
    PFN_vkResetCommandBuffer ResetCommandBuffer;
    PFN_vkBeginCommandBuffer BeginCommandBuffer;
    PFN_vkEndCommandBuffer EndCommandBuffer;
    PFN_vkCmdPipelineBarrier2 CmdPipelineBarrier2;
};

/* The frontal tells nvg-core which VkImage and aspect mask a resource id is (for image barriers). */
typedef int (*nvg_image_lookup_fn)(void *ctx, nvg_rid rid, VkImage *image, VkImageAspectFlags *aspect);

/* MTLCommandBufferStatus */
enum nvg_cb_status { NVG_CB_NOT_ENQUEUED = 0, NVG_CB_ENQUEUED = 1, NVG_CB_COMMITTED = 2, NVG_CB_SCHEDULED = 3,
                     NVG_CB_COMPLETED = 4, NVG_CB_ERROR = 5 };

struct nvg_pq;
struct nvg_cq;
struct nvg_cb;
typedef void (*nvg_cb_handler)(void *ctx, struct nvg_cb *cb);

/* Physical queue. Returns NULL with *vr set to the driver's error. NVG_PQ_EXPORTABLE creates the physical timeline
 * exportable as VK_EXTERNAL_SEMAPHORE_HANDLE_TYPE_OPAQUE_FD_BIT (the device must have VK_KHR_external_semaphore_fd):
 * NVGAccelerator arms IOSurface write holds with it (NVGA_HOLD_ARM_FD + the command buffer's physical value). */
#define NVG_PQ_EXPORTABLE 0x1u
struct nvg_pq *nvg_pq_create(VkDevice dev, const struct nvg_vk_fns *vk, VkQueue queue, uint32_t family, uint32_t flags,
                             VkResult *vr);
/* One fd for the physical timeline (the caller owns it). VK_ERROR_FEATURE_NOT_PRESENT without NVG_PQ_EXPORTABLE. */
VkResult nvg_pq_export_timeline(struct nvg_pq *pq, PFN_vkGetSemaphoreFdKHR get_fd, int *fd);
/* The physical timeline value a submitted command buffer signals (0 before it is scheduled). */
uint64_t nvg_cb_physical_value(struct nvg_cb *cb);
/* Waits for everything submitted, then stops both threads. Command buffers must be released first. */
void nvg_pq_destroy(struct nvg_pq *pq);
/* The physical timeline: value of the last submission the GPU finished (for nvg_rid_retire), and of the last one
 * handed to the driver. */
uint64_t nvg_pq_completed(struct nvg_pq *pq);
uint64_t nvg_pq_submitted(struct nvg_pq *pq);
int nvg_pq_lost(struct nvg_pq *pq);
/* Hazard tracking of this queue (nvg_exec.h). Resources are registered and removed under nvg_pq_hazards_lock; a
 * command buffer's first uses are resolved against it by the submit thread, in submission order, and run as a
 * prologue command buffer in the same VkSubmitInfo2. */
void nvg_pq_set_image_lookup(struct nvg_pq *pq, nvg_image_lookup_fn fn, void *ctx);
struct nvg_hz *nvg_pq_hazards_lock(struct nvg_pq *pq);
void nvg_pq_hazards_unlock(struct nvg_pq *pq);

/* Logical queue (MTLCommandQueue) on a physical queue. max_in_flight: Metal's maxCommandBufferCount (0 = 64):
 * nvg_cb_create blocks while that many command buffers of this queue are alive, as Metal does. */
struct nvg_cq *nvg_cq_create(struct nvg_pq *pq, uint32_t max_in_flight, VkResult *vr);
/* The owner's end of the queue. Command buffers still alive keep it until the last one is done (it may end inside a
 * completion handler). */
void nvg_cq_destroy(struct nvg_cq *cq);
VkSemaphore nvg_cq_timeline(struct nvg_cq *cq);

/* A new command buffer, already in the recording state (vkBeginCommandBuffer done). NULL on a driver error or a lost
 * device. The caller owns one reference. */
struct nvg_cb *nvg_cb_create(struct nvg_cq *cq);
VkCommandBuffer nvg_cb_vk(struct nvg_cb *cb);
enum nvg_cb_status nvg_cb_status(struct nvg_cb *cb);
VkResult nvg_cb_error(struct nvg_cb *cb);
/* Value this command buffer signals on its logical queue's timeline (0 until enqueued). */
uint64_t nvg_cb_value(struct nvg_cb *cb);
/* Handlers run on the submit thread (scheduled: after vkQueueSubmit2 returned) and on the completion thread
 * (completed), in registration order. Adding one after commit returns -1. */
/* The command buffer's own tracker (created on first use); encoders call nvg_hz_point on it and record the result
 * with nvg_cb_barrier. NULL when out of memory. */
struct nvg_hz *nvg_cb_hazards(struct nvg_cb *cb);
/* Records one vkCmdPipelineBarrier2 for these barriers (nothing when there are none). -1 when an image id is unknown
 * to the lookup. */
int nvg_cb_barrier(struct nvg_cb *cb, const struct nvg_hz_barriers *b);
int nvg_cb_on_scheduled(struct nvg_cb *cb, nvg_cb_handler fn, void *ctx);
int nvg_cb_on_completed(struct nvg_cb *cb, nvg_cb_handler fn, void *ctx);
/* encodeWaitForEvent / encodeSignalEvent for timeline semaphores (MTLEvent, MTLSharedEvent). Applied to the whole
 * submission: waits before any command, signals after all of them. */
int nvg_cb_wait_event(struct nvg_cb *cb, VkSemaphore sem, uint64_t value, VkPipelineStageFlags2 stages);
int nvg_cb_signal_event(struct nvg_cb *cb, VkSemaphore sem, uint64_t value);
/* enqueue reserves the position; commit ends recording and submits once every earlier-enqueued command buffer of
 * the queue is committed. commit enqueues first if needed. Returns -1 when called in the wrong state. */
int nvg_cb_enqueue(struct nvg_cb *cb);
int nvg_cb_commit(struct nvg_cb *cb);
void nvg_cb_wait_scheduled(struct nvg_cb *cb);
void nvg_cb_wait_completed(struct nvg_cb *cb);
void nvg_cb_retain(struct nvg_cb *cb);
void nvg_cb_release(struct nvg_cb *cb);

#endif
