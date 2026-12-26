/* SPDX-License-Identifier: GPL-3.0-only */
/* nvg-core synchronization and time (NVGMetal package "sincronización"): MTLEvent, MTLSharedEvent, MTLFence, GPU and
 * kernel times of command buffers, sampleTimestamps and the timestamp counter set. Design: metal/docs/02 §8; the queue
 * side (parts, holds, watcher, timestamp queries) is nvg_queue.h.
 *
 *  - Events are timeline semaphores (nvg_timeline). Metal's rules: the value starts at 0 and only grows; a wait holds
 *    the commands encoded after it, never the GPU queue of other MTLCommandQueues (nvg_queue holds the part instead);
 *    a host set (signaledValue) wakes waits and listeners. A shared event is created exportable
 *    (VK_KHR_external_semaphore_fd, OPAQUE_FD) when the device has it; an imported one is "foreign": its waits go
 *    when its counter gets there (the other process's signals cannot be predicted).
 *  - Fences: Metal orders work across encoders of one queue with updateFence/waitForFence, also for untracked
 *    resources and heaps, which the hazard tracker does not see. All of NVGMetal's queues are one VkQueue in
 *    submission order, so a fence is a memory barrier at the wait: from the stages that updated it (all of them when it
 *    was never updated as far as this thread knows) to the stages that wait. Compute and blit record it at once;
 *    render merges it into the barrier before its pass (nvg_fence_barrier).
 *  - Times: GPU timestamps (vkCmdWriteTimestamp2, nvg_queue) are converted to the host clock (nvg_host_ns) with
 *    calibrated timestamps (VK_KHR/EXT_calibrated_timestamps). When the driver's host domain is the same clock as ours
 *    (its value falls between two reads of ours) the driver's pair is used; otherwise the device tick is paired with
 *    the middle of our two reads and the deviation grows by half their distance. Calibration is refreshed when older
 *    than a second. Without the extension, or a queue without timestamp bits, GPU times are not reported (0), never
 *    estimated.
 *  - Counters: the one counter set NVGMetal offers is "timestamp" (MTLCommonCounterTimestamp), in device ticks,
 *    sampled at dispatch and blit boundaries; sampleTimestamps gives a CPU/GPU pair in the same units to convert them.
 *
 * Nothing here simulates the GPU: every value is the driver's or our own clock's. */
#ifndef NVG_SYNC_H
#define NVG_SYNC_H
#include <stddef.h>
#include <stdint.h>
#include <vulkan/vulkan_core.h>
#include "nvg_device.h"
#include "nvg_queue.h"

/* Starts the package on the device: the queue's host signals, watcher and command buffer timestamps, and the clock
 * calibration. NVGMTLDevice calls it right after nvg_frontal_open (nvg_frontal.h declares it too; a failure refuses
 * the device); events start the first part on their own (without the calibration). 0, or -1 with the reason in why.
 * Failing to calibrate is not an error: GPU times are then 0 (nvg_sync_clock says why). */
int nvg_sync_device_init(struct nvg_device *d, char *why, size_t why_len);

struct nvg_sync_clock {
    int timestamps;            /* command buffers write GPU timestamps */
    int calibrated;            /* GPU ticks convert to host time */
    int same_clock;            /* the driver's host domain is our clock (precise pairing) */
    VkTimeDomainKHR host_domain;   /* the host domain used with the device's (0 when none) */
    uint64_t deviation_ns;     /* uncertainty of the last calibration */
    double period_ns;          /* timestampPeriod */
    uint32_t valid_bits;       /* the queue family's timestampValidBits */
    uint32_t calibrations;
    char why[96];              /* why not calibrated, when not */
};
void nvg_sync_clock(struct nvg_device *d, struct nvg_sync_clock *out);
/* SEL-003: GPU timestamp ticks per second (1e9 / timestampPeriod, rounded); 0 when command buffers write none */
uint64_t nvg_sync_timestamp_hz(const struct nvg_sync_clock *c);

/* ---- events -------------------------------------------------------------------------------------------------------- */
#define NVG_EVENT_SHARED 0x1u        /* MTLSharedEvent: exportable when the device can export semaphores */
struct nvg_event;
/* NULL with the reason in why. */
struct nvg_event *nvg_event_create(struct nvg_device *d, uint32_t flags, char *why, size_t why_len);
/* An event of NVGMetal's own that lives for one signal and its wait (the bridge of Apple's shared events): a pooled
 * timeline and in *value the value to signal, above all it reached before. Give it back with nvg_event_recycle only
 * once that value was reached; otherwise drop it with nvg_event_release. */
struct nvg_event *nvg_event_transient(struct nvg_device *d, uint64_t *value, char *why, size_t why_len);
void nvg_event_recycle(struct nvg_event *e);
/* An event of another device or process from its exported fd (newSharedEventWithHandle:). The fd is the device's
 * from then on (Vulkan's rule for OPAQUE_FD) when this succeeds; the caller keeps it on failure. */
struct nvg_event *nvg_event_import_fd(struct nvg_device *d, int fd, char *why, size_t why_len);
/* A new fd for the event's payload (the caller owns it). VK_ERROR_FEATURE_NOT_PRESENT when it is not exportable. */
VkResult nvg_event_export_fd(struct nvg_event *e, int *fd);
int nvg_event_exportable(const struct nvg_event *e);
int nvg_event_foreign(const struct nvg_event *e);
void nvg_event_retain(struct nvg_event *e);
void nvg_event_release(struct nvg_event *e);
/* signaledValue (the counter; 0 on a driver error, with *err set when given) */
uint64_t nvg_event_value(struct nvg_event *e, VkResult *err);
/* setSignaledValue: 1 when the value is not larger (nothing changes), 0 when set, < 0 a VkResult */
int nvg_event_set_value(struct nvg_event *e, uint64_t value);
/* waitUntilSignaledValue:timeoutMS: 0 reached, 1 timed out, < 0 a VkResult (VK_ERROR_DEVICE_LOST) */
int nvg_event_wait(struct nvg_event *e, uint64_t value, uint64_t timeout_ns);
/* notifyListener:atValue:block: fn(ctx, 0) once the value is reached, fn(ctx, -1) if the device is lost or destroyed
 * first; exactly once. The event stays alive until then. 0, or -1. */
int nvg_event_notify(struct nvg_event *e, uint64_t value, nvg_notify_fn fn, void *ctx);
/* encodeWaitForEvent / encodeSignalEvent on a command buffer, between encoders (the event is kept until the command
 * buffer is done). -1 with the command buffer failed (nvg_cmd_fail) on a wrong device or no memory. */
int nvg_cmd_wait_event(struct nvg_cmd *c, struct nvg_event *e, uint64_t value);
int nvg_cmd_signal_event(struct nvg_cmd *c, struct nvg_event *e, uint64_t value);
struct nvg_timeline *nvg_event_timeline(struct nvg_event *e);

/* ---- fences -------------------------------------------------------------------------------------------------------- */
struct nvg_fence { _Atomic uint64_t stages; _Atomic int updated; };
#define NVG_FENCE_INIT { 0, 0 }
/* the stages of each encoder kind (render: nvg_render_stages) */
#define NVG_STAGES_COMPUTE VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT
#define NVG_STAGES_BLIT    VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT
/* MTLRenderStages (Vertex 1, Fragment 2, Tile 4, Object 8, Mesh 16) as Vulkan stages; mesh: the device has mesh
 * shaders enabled (else Object/Mesh map to nothing, as no such stage can run). Tile: fragment work. */
VkPipelineStageFlags2 nvg_render_stages(uint32_t mtl_stages, int mesh);
/* updateFence: (render: afterStages) */
void nvg_fence_update(struct nvg_fence *f, VkPipelineStageFlags2 after);
/* waitForFence: (render: beforeStages): the memory barrier, merged into b (for a render pass: before it begins) */
void nvg_fence_barrier(struct nvg_fence *f, VkPipelineStageFlags2 before, struct nvg_hz_barriers *b);
/* waitForFence: in a compute or blit encoder, recorded now. -1 after an error. */
int nvg_cmd_fence_wait(struct nvg_cmd *c, struct nvg_fence *f, VkPipelineStageFlags2 before);

/* ---- times --------------------------------------------------------------------------------------------------------- */
/* GPUStartTime/GPUEndTime in host seconds (CACurrentMediaTime's clock); -1 when not measured (0 is then reported). */
int nvg_sync_gpu_times(struct nvg_device *d, struct nvg_cb *cb, double *start, double *end);
/* kernelStartTime/kernelEndTime in host seconds (0 before the submit) */
void nvg_sync_kernel_times(struct nvg_cb *cb, double *start, double *end);
static inline double nvg_host_seconds(uint64_t ns) { return (double)ns * 1e-9; }
/* sampleTimestamps:gpuTimestamp: our clock in ns and the device's ticks read together; -1 without calibration. */
int nvg_sync_sample_timestamps(struct nvg_device *d, uint64_t *cpu_ns, uint64_t *gpu_ticks);
/* ticks -> host ns with the current calibration; -1 without one */
int nvg_sync_ticks_to_host(struct nvg_device *d, uint64_t ticks, uint64_t *host_ns);

/* ---- counters (the "timestamp" set) -------------------------------------------------------------------------------- */
#define NVG_COUNTER_ERROR 0xffffffffffffffffull   /* MTLCounterErrorValue: a sample not taken or not finished */
struct nvg_counter_buffer;
/* NULL with the reason (no timestamps on this queue, no memory). */
struct nvg_counter_buffer *nvg_counter_buffer_create(struct nvg_device *d, uint32_t count, char *why, size_t why_len);
uint32_t nvg_counter_buffer_count(const struct nvg_counter_buffer *b);
/* released after the GPU is done with it */
void nvg_counter_buffer_destroy(struct nvg_device *d, struct nvg_counter_buffer *b);
/* sampleCountersInBuffer:atSampleIndex:withBarrier: at a dispatch or blit boundary. barrier: after all earlier commands
 * finished (else as soon as the GPU reaches it). -1 after an error (a bad index fails the command buffer). */
int nvg_cmd_sample_counter(struct nvg_cmd *c, struct nvg_counter_buffer *b, uint32_t index, int barrier);
/* render: the reset a sample inside a pass needs, recorded before the pass; then nvg_cmd_write_counter inside it */
int nvg_cmd_reset_counter(struct nvg_cmd *c, struct nvg_counter_buffer *b, uint32_t index);
int nvg_cmd_write_counter(struct nvg_cmd *c, struct nvg_counter_buffer *b, uint32_t index, VkPipelineStageFlags2 stage);
/* resolveCounters:inRange:destinationBuffer:destinationOffset: (blit): 8 bytes per sample, NVG_COUNTER_ERROR where no
 * sample finished. */
int nvg_cmd_resolve_counters(struct nvg_cmd *c, struct nvg_counter_buffer *b, uint32_t first, uint32_t count,
                             const struct nvg_buffer *dst, uint64_t offset);
/* resolveCounterRange: on the CPU (values in out, NVG_COUNTER_ERROR where not available). 0, or a VkResult. */
int nvg_counter_buffer_read(struct nvg_device *d, struct nvg_counter_buffer *b, uint32_t first, uint32_t count, uint64_t *out);

#endif
