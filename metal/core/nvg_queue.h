/* SPDX-License-Identifier: GPL-3.0-only */
/* nvg-core queues and command buffers (NVGMetal M3; design 2508c38b:docs/historico/diseno/02-modelo-ejecucion.md §4 and §8).
 *
 *  - Physical queue (nvg_pq): one VkQueue of the proprietary driver, with its own timeline semaphore, one submit
 *    thread that batches contiguous submissions into a single vkQueueSubmit2 and one completion thread that waits on
 *    the timeline (vkWaitSemaphores) and runs completion in submission order.
 *  - Logical queue (nvg_cq) = MTLCommandQueue: a timeline semaphore of its own. Command buffers execute in enqueue
 *    order; one committed before an earlier-enqueued one waits for it (Metal's rule), with no CPU wait in the app.
 *  - Command buffer (nvg_cb) = MTLCommandBuffer: primary VkCommandBuffers from the command buffer's own pool, the
 *    MTLCommandBufferStatus states, scheduled/completed handlers, event waits and signals, waitUntilScheduled/Completed.
 *    A command buffer goes back to its pool after it completed AND its owner released it.
 *
 * Events (package "sincronización", Metal's rules):
 *  - encodeWaitForEvent / encodeSignalEvent go between encoders and act there: the commands encoded before a wait do
 *    not wait, the signal follows only the commands encoded before it. A command buffer is therefore recorded in
 *    parts: a wait after recorded commands (or after a signal) starts a new part, a command recorded after a signal
 *    starts a new part. Each part is one VkSubmitInfo2 (its waits, its VkCommandBuffer, its signals); the last part
 *    also signals the logical and physical timelines.
 *  - All logical queues share one VkQueue, and a GPU wait in a VkQueue stops everything behind it. So a part is
 *    handed to the driver only once each of its waits can be met by a signal already handed to this queue or made
 *    by the host (nvg_timeline.pending), or already reached (the counter). Until then the part, and every later
 *    command buffer of its logical queue, stays with the submit thread (status Committed, as Metal's "waiting for
 *    dependencies"); other logical queues keep going. Nothing waits on the CPU in the app's threads.
 *  - An event's value only grows (Metal: a signal or a host set with a value not larger than the current one changes
 *    nothing). Vulkan requires every signal of a timeline to be larger than the previous: a GPU signal not larger than
 *    what is already pending is left out of the submission, and a host signal while GPU signals are still pending goes
 *    through the queue (an empty vkQueueSubmit2 with that signal), after them.
 *  - Timelines signaled outside this device (an imported MTLSharedEvent: nvg_timeline.foreign) cannot be predicted:
 *    a part waiting on one goes when its counter reaches the value; the watcher thread waits for that (vkWaitSemaphores,
 *    woken by a semaphore of its own, never polled) and also runs nvg_pq_notify requests (notifyListener).
 *  - GPU times: with nvg_pq_set_sync timestamps on, each command buffer writes a timestamp when its first part starts
 *    and one after its last part's commands (vkCmdWriteTimestamp2); they are read when it completes (nvg_cb_gpu_ticks)
 *    and converted to host time by nvg_sync (calibrated timestamps). kernelStartTime/kernelEndTime are the host times
 *    around the vkQueueSubmit2 calls that carried its first and last part (nvg_cb_kernel_ns).
 *
 * nvg-core never adds CPU waits of its own: frames in flight are bounded by the app and its drawables. A device loss
 * (VK_ERROR_DEVICE_LOST from submit or wait) completes every pending command buffer with NVG_CB_ERROR; nothing is
 * retried on another path. Command buffers made after the loss still exist and complete with the same error at commit. Vulkan entry points come from the caller (nvg_runtime_vk), never from a loader. */
#ifndef NVG_QUEUE_H
#define NVG_QUEUE_H
#include <stdint.h>
#include <vulkan/vulkan_core.h>
#include <stdatomic.h>
#include <time.h>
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
    PFN_vkResetCommandPool ResetCommandPool;   /* a reused command buffer resets its whole pool (nvg_cb_create) */
};

/* What nvg_sync adds (nvg_pq_set_sync): host signals, the watcher, and the timestamp queries of command buffers. */
struct nvg_vk_sync_fns {
    PFN_vkSignalSemaphore SignalSemaphore;
    PFN_vkCreateQueryPool CreateQueryPool;
    PFN_vkDestroyQueryPool DestroyQueryPool;
    PFN_vkCmdResetQueryPool CmdResetQueryPool;
    PFN_vkCmdWriteTimestamp2 CmdWriteTimestamp2;
    PFN_vkGetQueryPoolResults GetQueryPoolResults;
};

/* A timeline semaphore that command buffers wait on and signal (MTLEvent, MTLSharedEvent). Owned by its creator
 * (nvg_sync), which keeps it alive while a command buffer, a held part or a notification names it. */
struct nvg_timeline {
    VkSemaphore sem;
    _Atomic uint64_t pending;   /* the largest value a signal already handed to this device's queue, or made by the
                                   host, will set (Metal's value only grows) */
    uint32_t foreign;           /* also signaled outside this device (imported): only its counter is known */
};

/* The host clock of every time nvg-core reports, in ns: mach_absolute_time's on macOS (the one CACurrentMediaTime and
 * Metal's GPUStartTime use; read through <mach/mach_time.h>, which a unit's _POSIX_C_SOURCE does not hide, unlike
 * CLOCK_UPTIME_RAW); CLOCK_MONOTONIC elsewhere (host tests). */
#ifdef __APPLE__
#include <mach/mach_time.h>
static inline uint64_t nvg_host_ns(void)
{
    static mach_timebase_info_data_t tb;          /* per unit; 1/1 on x86_64 */
    if (!tb.denom) mach_timebase_info(&tb);
    uint64_t t = mach_absolute_time();
    if (tb.numer == tb.denom) return t;
    return t / tb.denom * tb.numer + t % tb.denom * tb.numer / tb.denom;   /* no overflow for 32-bit numer/denom */
}
#else
static inline uint64_t nvg_host_ns(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000000000ull + (uint64_t)t.tv_nsec;
}
#endif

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
uint32_t nvg_pq_family(const struct nvg_pq *pq);
/* Sync functions, once, before the first command buffer that should be timed. timestamp_bits: the queue family's
 * timestampValidBits (0: no GPU times). Starts the watcher thread. 0, or a VkResult. */
int nvg_pq_set_sync(struct nvg_pq *pq, const struct nvg_vk_sync_fns *f, uint32_t timestamp_bits);
/* Host signal with Metal's rule (signaledValue = value): 1 when the value is not larger than the current or pending
 * one (nothing changes), 0 when signaled, a VkResult (< 0) on a driver error. Needs nvg_pq_set_sync. */
int nvg_pq_signal(struct nvg_pq *pq, struct nvg_timeline *tl, uint64_t value);
/* fn(ctx, 0) once the timeline's counter reaches value, on the watcher thread (at once, on the caller's thread, when
 * it already has); fn(ctx, -1) when the device is lost or the queue destroyed first. Exactly one call per request.
 * 0, or -1 on no memory or without nvg_pq_set_sync. */
typedef void (*nvg_notify_fn)(void *ctx, int status);
int nvg_pq_notify(struct nvg_pq *pq, struct nvg_timeline *tl, uint64_t value, nvg_notify_fn fn, void *ctx);
/* Destroys a timeline's semaphore once the watcher no longer waits on it (an event's last reference). */
void nvg_pq_destroy_timeline(struct nvg_pq *pq, VkSemaphore sem);
/* The submit thread looks at held command buffers again (after a host signal). */
void nvg_pq_kick(struct nvg_pq *pq);
/* Waits for everything submitted, then stops both threads. Command buffers must be released first. */
void nvg_pq_destroy(struct nvg_pq *pq);
/* B5 (device rebuild). nvg_pq_detach, on a lost queue only (-1 otherwise): stops its threads (committed work ends in
 * error, notifications get -1), then destroys every object it and its logical queues made on the lost device (timelines,
 * command pools, timestamp pools); the structs stay, command buffers the app still holds included, and the sync
 * functions are forgotten (nvg_pq_set_sync again). nvg_pq_attach puts them on the new device: timelines made again at
 * the values reached (physical and every logical queue's), threads restarted; a command buffer struct gets a new pool at
 * its next use. Between the two the old device can be destroyed. */
/* vkDeviceWaitIdle of a lost device, with the queue held: vkDeviceWaitIdle needs every queue externally synchronized,
 * and the submit thread may still be in vkQueueSubmit2. Only for a lost queue: a live one may wait on a host signal
 * that needs the same lock. */
void nvg_pq_wait_idle_lost(struct nvg_pq *pq, PFN_vkDeviceWaitIdle wait_idle);
int nvg_pq_detach(struct nvg_pq *pq);
VkResult nvg_pq_attach(struct nvg_pq *pq, VkDevice dev, const struct nvg_vk_fns *vk, VkQueue queue);
/* The physical timeline: value of the last submission the GPU finished (for nvg_rid_retire), and of the last one
 * handed to the driver. */
uint64_t nvg_pq_completed(struct nvg_pq *pq);
uint64_t nvg_pq_submitted(struct nvg_pq *pq);
/* Commit order, for releases that must outlive every command buffer committed so far: nvg_pq_committed is the number
 * of the last commit; nvg_pq_retired the highest n such that commits 1..n have all finished (completed or failed). A
 * committed command buffer counts from its commit on, before the submit thread gives it a physical value (it may be
 * held behind cq's enqueue order or an event, and physical values do not follow commit order then). */
uint64_t nvg_pq_committed(struct nvg_pq *pq);
uint64_t nvg_pq_retired(struct nvg_pq *pq);
/* waits, woken by completions (no polling), until nvg_pq_retired reaches want or the queue is lost; -1 past limit_ns */
int nvg_pq_wait_retired(struct nvg_pq *pq, uint64_t want, uint64_t limit_ns);
int nvg_pq_lost(struct nvg_pq *pq);
/* host tests of the rebuild only (B5): the queue behaves as after a device loss */
void nvg_pq_test_lose(struct nvg_pq *pq);
/* Hazard tracking of this queue (nvg_exec.h). Resources are registered and removed under nvg_pq_hazards_lock; a
 * command buffer's first uses are resolved against it by the submit thread, in submission order, and run as a
 * prologue command buffer in the same VkSubmitInfo2. */
void nvg_pq_set_image_lookup(struct nvg_pq *pq, nvg_image_lookup_fn fn, void *ctx);
struct nvg_hz *nvg_pq_hazards_lock(struct nvg_pq *pq);
void nvg_pq_hazards_unlock(struct nvg_pq *pq);

/* Logical queue (MTLCommandQueue) on a physical queue. max_in_flight: Metal's maxCommandBufferCount (0 = 64):
 * nvg_cb_create blocks while that many command buffers of this queue are alive, as Metal does. */
/* sparse binds through the physical queue (vkQueueBindSparse): set_sparse once per device, then each bind runs after
 * what was already submitted and before what is submitted later; 0, or -1 without it, or a VkResult */
int nvg_pq_set_sparse(struct nvg_pq *pq, PFN_vkQueueBindSparse bind);
int nvg_pq_bind_sparse(struct nvg_pq *pq, const VkBindSparseInfo *binds);

struct nvg_cq *nvg_cq_create(struct nvg_pq *pq, uint32_t max_in_flight, VkResult *vr);
/* The owner's end of the queue. Command buffers still alive keep it until the last one is done (it may end inside a
 * completion handler). */
void nvg_cq_destroy(struct nvg_cq *cq);
VkSemaphore nvg_cq_timeline(struct nvg_cq *cq);

/* A new command buffer, already in the recording state (vkBeginCommandBuffer done). NULL on a driver error or a lost
 * device. The caller owns one reference. */
struct nvg_cb *nvg_cb_create(struct nvg_cq *cq);
/* The VkCommandBuffer to record into now. It changes at event waits and signals (parts): ask for it for each
 * recording, never keep it across an encodeWaitForEvent/encodeSignalEvent. */
VkCommandBuffer nvg_cb_vk(struct nvg_cb *cb);
/* The next nvg_cb_vk starts a new part: after commands recorded by code that is not nvg-core's (NGX), whose
 * pipelines, descriptor sets and push constants nvg-core's caches of the current VkCommandBuffer do not know. */
void nvg_cb_split_next(struct nvg_cb *cb);
/* How many parts (VkSubmitInfo2) the command buffer has so far. */
uint32_t nvg_cb_parts(const struct nvg_cb *cb);
enum nvg_cb_status nvg_cb_status(struct nvg_cb *cb);
/* True once any part was passed to vkQueueSubmit2; failure is not proof of GPU idle. */
int nvg_cb_submit_attempted(struct nvg_cb *cb);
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
/* Keeps something from being moved or freed under the command buffer: fn(a, b) runs once when the command buffer
 * completes, fails or is dropped (before nvg_pq_retired can pass it). The same (a, b) twice in one command buffer is
 * pinned once. 0 pinned, 1 already pinned by this command buffer, -1 after commit or on no memory (nothing pinned). */
typedef void (*nvg_cb_unpin_fn)(void *a, void *b);
int nvg_cb_pin(struct nvg_cb *cb, void *a, void *b, nvg_cb_unpin_fn fn);
int nvg_cb_on_scheduled(struct nvg_cb *cb, nvg_cb_handler fn, void *ctx);
int nvg_cb_on_completed(struct nvg_cb *cb, nvg_cb_handler fn, void *ctx);
/* encodeWaitForEvent / encodeSignalEvent on a timeline (MTLEvent, MTLSharedEvent), between encoders: the wait holds
 * the commands recorded after it (stages: the stages that wait, 0 = all), the signal follows the commands recorded
 * before it. The timeline must outlive the command buffer's completion. -1 after commit or on no memory. */
int nvg_cb_wait_event(struct nvg_cb *cb, struct nvg_timeline *tl, uint64_t value, VkPipelineStageFlags2 stages);
int nvg_cb_signal_event(struct nvg_cb *cb, struct nvg_timeline *tl, uint64_t value);
/* GPU timestamps (device ticks) when the command buffer started and ended; 0 when measured, -1 when not (timestamps
 * off, the command buffer not completed, or ended in error). */
int nvg_cb_gpu_ticks(struct nvg_cb *cb, uint64_t *start, uint64_t *end);
/* NVG_CB_TRACE=1 (nvg_queue.c, D5b): events between command buffers, kept and printed with the phases; ns. */
enum { NVG_TRACE_COMMIT_GAP, NVG_TRACE_WAIT, NVG_TRACE_PRESENT_GAP, NVG_TRACE_PRESENT_DELAY, NVG_TRACE_EV_N };
int nvg_trace_on(void);
void nvg_trace_event(int kind, uint64_t ns);
/* Host times (nvg_host_ns) around the vkQueueSubmit2 calls that carried the first and the last part; 0 before. */
void nvg_cb_kernel_ns(struct nvg_cb *cb, uint64_t *start, uint64_t *end);
/* enqueue reserves the position; commit ends recording and submits once every earlier-enqueued command buffer of
 * the queue is committed. commit enqueues first if needed. Returns -1 when called in the wrong state. */
int nvg_cb_enqueue(struct nvg_cb *cb);
int nvg_cb_commit(struct nvg_cb *cb);
void nvg_cb_wait_scheduled(struct nvg_cb *cb);
/* commitAndWaitUntilSubmitted: returns once the submit thread has the command buffer, so its place in the device's
 * queue is fixed; it does not wait for its event waits (a held command buffer counts as submitted, as in Metal, where
 * the kernel holds it). Only after nvg_cb_commit. */
void nvg_cb_wait_submitted(struct nvg_cb *cb);
/* Apple's OpenGL renderer's flush (commitAndWaitUntilSubmitted, ~100 a frame): returns once the command buffer is on the
 * device queue's submit list behind everything committed before it, without waiting for the submit thread to take
 * it (no thread hop). Its place in the device's order is as fixed as after nvg_cb_wait_submitted; what differs is only
 * that the submit thread may not have run its hazard tracking yet (which later command buffers see in order anyway). */
void nvg_cb_wait_placed(struct nvg_cb *cb);
/* returns after the completed handlers ran (inside one of them, as soon as the status is final); the scheduled handlers
 * of a submission all run before any of its command buffers completes */
void nvg_cb_wait_completed(struct nvg_cb *cb);
void nvg_cb_retain(struct nvg_cb *cb);
void nvg_cb_release(struct nvg_cb *cb);

#endif
