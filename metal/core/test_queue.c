/* SPDX-License-Identifier: Apache-2.0 */
/* Host tests of nvg_queue.c. No GPU: a double of the Vulkan entry points records what nvg-core asks of the driver
 * and lets the test decide when a timeline value is reached. This checks submission order, batching, enqueue order,
 * handlers, waits, recycling and device loss; it says nothing about the GPU itself (that is the job of MetalTest on
 * the RTX 5050). */
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "nvg_queue.h"

static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

/* ---- API double ---- */
#define MAXSEM 16
#define MAXSUB 256
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t cv = PTHREAD_COND_INITIALIZER;
static uint64_t sem_val[MAXSEM + 1];
static int nsem, sem_destroyed, pools, pools_destroyed, begins, ends, resets;
static VkResult submit_result = VK_SUCCESS, wait_result = VK_SUCCESS;
static int submit_calls;
struct rec { VkCommandBuffer cb; uint64_t lval, pval; uint32_t nwaits, nsignals, ncbs; };
static int nbarriers; static VkDependencyInfo last_dep; static VkImageMemoryBarrier2 last_img; static VkCommandBuffer last_barrier_cb;
static int allocs;
static struct rec subs[MAXSUB];
static int nsubs;
static uint32_t submit_batch_sizes[MAXSUB];

static VkResult d_CreateSemaphore(VkDevice d, const VkSemaphoreCreateInfo *ci, const VkAllocationCallbacks *a, VkSemaphore *s)
{
    (void)d; (void)a;
    const VkSemaphoreTypeCreateInfo *t = ci->pNext;
    if (!t || t->semaphoreType != VK_SEMAPHORE_TYPE_TIMELINE) return VK_ERROR_FEATURE_NOT_PRESENT;
    pthread_mutex_lock(&mu); *s = (VkSemaphore)(uintptr_t)++nsem; sem_val[nsem] = 0; pthread_mutex_unlock(&mu);
    return VK_SUCCESS;
}
static void d_DestroySemaphore(VkDevice d, VkSemaphore s, const VkAllocationCallbacks *a) { (void)d; (void)s; (void)a; sem_destroyed++; }
static VkResult d_GetSemaphoreCounterValue(VkDevice d, VkSemaphore s, uint64_t *v)
{
    (void)d; pthread_mutex_lock(&mu); *v = sem_val[(uintptr_t)s]; pthread_mutex_unlock(&mu); return VK_SUCCESS;
}
static VkResult d_WaitSemaphores(VkDevice d, const VkSemaphoreWaitInfo *wi, uint64_t timeout)
{
    (void)d;
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    uint64_t ns = (uint64_t)ts.tv_nsec + timeout;
    ts.tv_sec += (time_t)(ns / 1000000000ull); ts.tv_nsec = (long)(ns % 1000000000ull);
    pthread_mutex_lock(&mu);
    for (;;) {
        if (wait_result != VK_SUCCESS) { VkResult r = wait_result; pthread_mutex_unlock(&mu); return r; }
        if (sem_val[(uintptr_t)wi->pSemaphores[0]] >= wi->pValues[0]) break;
        if (pthread_cond_timedwait(&cv, &mu, &ts)) { pthread_mutex_unlock(&mu); return VK_TIMEOUT; }
    }
    pthread_mutex_unlock(&mu);
    return VK_SUCCESS;
}
static VkResult d_QueueSubmit2(VkQueue q, uint32_t n, const VkSubmitInfo2 *s, VkFence f)
{
    (void)q; (void)f;
    pthread_mutex_lock(&mu);
    VkResult r = submit_result;
    if (r == VK_SUCCESS) {
        submit_batch_sizes[submit_calls++] = n;
        for (uint32_t i = 0; i < n && nsubs < MAXSUB; i++) {
            uint32_t ns = s[i].signalSemaphoreInfoCount;
            uint32_t nc = s[i].commandBufferInfoCount;
            subs[nsubs++] = (struct rec){ s[i].pCommandBufferInfos[nc - 1].commandBuffer,
                                          s[i].pSignalSemaphoreInfos[ns - 2].value, s[i].pSignalSemaphoreInfos[ns - 1].value,
                                          s[i].waitSemaphoreInfoCount, ns, nc };
        }
    }
    pthread_mutex_unlock(&mu);
    return r;
}
static VkResult d_CreateCommandPool(VkDevice d, const VkCommandPoolCreateInfo *ci, const VkAllocationCallbacks *a, VkCommandPool *p)
{
    (void)d; (void)a;
    if (!(ci->flags & VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT)) return VK_ERROR_FEATURE_NOT_PRESENT;
    pthread_mutex_lock(&mu); *p = (VkCommandPool)(uintptr_t)(1000 + ++pools); pthread_mutex_unlock(&mu);
    return VK_SUCCESS;
}
static void d_DestroyCommandPool(VkDevice d, VkCommandPool p, const VkAllocationCallbacks *a) { (void)d; (void)p; (void)a; pools_destroyed++; }
static VkResult d_AllocateCommandBuffers(VkDevice d, const VkCommandBufferAllocateInfo *ai, VkCommandBuffer *cb)
{
    (void)d; pthread_mutex_lock(&mu); *cb = (VkCommandBuffer)(uintptr_t)((uintptr_t)ai->commandPool * 100 + (uintptr_t)++allocs); pthread_mutex_unlock(&mu); return VK_SUCCESS;
}
static VkResult d_ResetCommandBuffer(VkCommandBuffer c, VkCommandBufferResetFlags f) { (void)c; (void)f; resets++; return VK_SUCCESS; }
static VkResult d_BeginCommandBuffer(VkCommandBuffer c, const VkCommandBufferBeginInfo *b) { (void)c; (void)b; begins++; return VK_SUCCESS; }
static VkResult d_EndCommandBuffer(VkCommandBuffer c) { (void)c; ends++; return VK_SUCCESS; }

static void d_CmdPipelineBarrier2(VkCommandBuffer c, const VkDependencyInfo *di)
{
    pthread_mutex_lock(&mu);
    nbarriers++; last_dep = *di; last_barrier_cb = c;
    if (di->imageMemoryBarrierCount) last_img = di->pImageMemoryBarriers[0];
    pthread_mutex_unlock(&mu);
}
static int lookup(void *ctx, nvg_rid rid, VkImage *image, VkImageAspectFlags *aspect)
{
    (void)ctx;
    if (rid != 401) return -1;
    *image = (VkImage)(uintptr_t)0x401; *aspect = VK_IMAGE_ASPECT_COLOR_BIT;
    return 0;
}

static const struct nvg_vk_fns fns = { d_CreateSemaphore, d_DestroySemaphore, d_GetSemaphoreCounterValue, d_WaitSemaphores,
                                       d_QueueSubmit2, d_CreateCommandPool, d_DestroyCommandPool, d_AllocateCommandBuffers,
                                       d_ResetCommandBuffer, d_BeginCommandBuffer, d_EndCommandBuffer,
                                       d_CmdPipelineBarrier2 };

/* the test plays the driver: physical timeline (semaphore 1) reaches v */
static void reach(uint64_t v)
{
    pthread_mutex_lock(&mu);
    if (v > sem_val[1]) sem_val[1] = v;
    pthread_cond_broadcast(&cv);
    pthread_mutex_unlock(&mu);
}
static int submitted_count(void) { pthread_mutex_lock(&mu); int n = nsubs; pthread_mutex_unlock(&mu); return n; }
static void spin_until_submitted(int n)
{
    for (int i = 0; i < 2000 && submitted_count() < n; i++) { struct timespec t = { 0, 1000000 }; nanosleep(&t, NULL); }
}

struct log { pthread_mutex_t mu; int n; char ev[64][16]; };
static void logit(struct log *l, const char *what, struct nvg_cb *cb)
{
    pthread_mutex_lock(&l->mu);
    if (l->n < 64) snprintf(l->ev[l->n++], 16, "%s%llu", what, (unsigned long long)nvg_cb_value(cb));
    pthread_mutex_unlock(&l->mu);
}
static void on_sched(void *ctx, struct nvg_cb *cb) { logit(ctx, "S", cb); }
static void on_done(void *ctx, struct nvg_cb *cb) { logit(ctx, "C", cb); }

int main(void)
{
    VkResult vr;
    VkDevice dev = (VkDevice)(uintptr_t)1;
    VkQueue q = (VkQueue)(uintptr_t)2;
    struct nvg_pq *pq = nvg_pq_create(dev, &fns, q, 0, 0, &vr);
    CHECK(pq && vr == VK_SUCCESS, "pq");
    struct nvg_cq *cq = nvg_cq_create(pq, 4, &vr);
    CHECK(cq && vr == VK_SUCCESS && nvg_cq_timeline(cq) == (VkSemaphore)(uintptr_t)2, "cq");
    struct log lg = { PTHREAD_MUTEX_INITIALIZER, 0, { { 0 } } };

    /* 1. one command buffer: enqueue order value, scheduled after submit, completed when the timeline passes */
    struct nvg_cb *a = nvg_cb_create(cq);
    CHECK(a && nvg_cb_status(a) == NVG_CB_NOT_ENQUEUED && begins == 1, "create");
    CHECK(nvg_cb_on_scheduled(a, on_sched, &lg) == 0 && nvg_cb_on_completed(a, on_done, &lg) == 0, "handlers");
    CHECK(nvg_cb_commit(a) == 0 && nvg_cb_commit(a) == -1, "commit once");
    CHECK(nvg_cb_on_completed(a, on_done, &lg) == -1, "no handler after commit");
    nvg_cb_wait_scheduled(a);
    CHECK(nvg_cb_status(a) == NVG_CB_SCHEDULED && ends == 1, "scheduled");
    CHECK(nsubs == 1 && subs[0].lval == 1 && subs[0].pval == 1 && subs[0].nsignals == 2, "signals logical 1, physical 1");
    reach(1);
    nvg_cb_wait_completed(a);
    CHECK(nvg_cb_status(a) == NVG_CB_COMPLETED && nvg_cb_error(a) == VK_SUCCESS, "completed");
    CHECK(nvg_cb_physical_value(a) == 1, "physical value for the hold");
    int fd = -1;
    CHECK(nvg_pq_export_timeline(pq, NULL, &fd) == VK_ERROR_FEATURE_NOT_PRESENT && fd == -1, "not exportable");
    CHECK(nvg_pq_completed(pq) == 1 && nvg_pq_submitted(pq) == 1, "physical timeline");
    nvg_cb_release(a);

    /* 2. enqueue order wins over commit order: b enqueued first, c committed first -> c waits for b */
    struct nvg_cb *b = nvg_cb_create(cq), *c = nvg_cb_create(cq);
    CHECK(b && c && pools == 2 && resets == 1, "second create reuses a's pool, third makes one");
    nvg_cb_on_scheduled(b, on_sched, &lg); nvg_cb_on_completed(b, on_done, &lg);
    nvg_cb_on_scheduled(c, on_sched, &lg); nvg_cb_on_completed(c, on_done, &lg);
    CHECK(nvg_cb_enqueue(b) == 0 && nvg_cb_enqueue(c) == 0 && nvg_cb_enqueue(c) == -1, "enqueue");
    CHECK(nvg_cb_value(b) == 2 && nvg_cb_value(c) == 3, "values");
    nvg_cb_commit(c);
    { struct timespec t = { 0, 20000000 }; nanosleep(&t, NULL); }
    CHECK(submitted_count() == 1 && nvg_cb_status(c) == NVG_CB_COMMITTED, "c held until b commits");
    nvg_cb_commit(b);
    spin_until_submitted(3);
    CHECK(nsubs == 3 && subs[1].lval == 2 && subs[2].lval == 3 && subs[1].pval == 2 && subs[2].pval == 3, "b then c");
    reach(3);
    nvg_cb_wait_completed(c);
    CHECK(nvg_cb_status(b) == NVG_CB_COMPLETED, "b completed before c");
    nvg_cb_release(b); nvg_cb_release(c);
    pthread_mutex_lock(&lg.mu);
    const char *want[] = { "S1", "C1", "S2", "S3", "C2", "C3" };
    CHECK(lg.n == 6, "events %d", lg.n);
    for (int i = 0; i < 6 && i < lg.n; i++) CHECK(!strcmp(lg.ev[i], want[i]), "event %d: %s, want %s", i, lg.ev[i], want[i]);
    pthread_mutex_unlock(&lg.mu);
    CHECK(submit_batch_sizes[1] == 2, "b and c went in one vkQueueSubmit2 (%u)", submit_batch_sizes[1]);

    /* 3. events: waits and signals ride on the submission */
    struct nvg_cb *e = nvg_cb_create(cq);
    VkSemaphore ev = (VkSemaphore)(uintptr_t)9;
    CHECK(nvg_cb_wait_event(e, ev, 5, 0) == 0 && nvg_cb_signal_event(e, ev, 6) == 0, "events");
    nvg_cb_commit(e);
    nvg_cb_wait_scheduled(e);
    CHECK(subs[3].nwaits == 1 && subs[3].nsignals == 3 && subs[3].pval == 4, "event submit");
    reach(4);
    nvg_cb_wait_completed(e);
    nvg_cb_release(e);

    /* 4. maxCommandBufferCount = 4: four live command buffers at once, their pools reused afterwards */
    struct nvg_cb *m[4];
    for (int i = 0; i < 4; i++) m[i] = nvg_cb_create(cq);
    CHECK(m[0] && m[1] && m[2] && m[3], "4 alive");
    for (int i = 0; i < 4; i++) nvg_cb_commit(m[i]);
    spin_until_submitted(8);
    reach(8);
    for (int i = 0; i < 4; i++) { nvg_cb_wait_completed(m[i]); nvg_cb_release(m[i]); }
    CHECK(pools == 4, "pools are reused: %d", pools);

    /* 5. a released-but-running command buffer stays until completion; the caller's release is not a GPU wait */
    struct nvg_cb *r = nvg_cb_create(cq);
    nvg_cb_retain(r);
    nvg_cb_commit(r);
    nvg_cb_release(r);
    nvg_cb_wait_scheduled(r);
    reach(9);
    nvg_cb_wait_completed(r);
    nvg_cb_release(r);

    /* 5b. hazards: a render target's first use becomes a prologue resolved at submit; a barrier inside the command
     * buffer goes into the command buffer itself */
    nvg_pq_set_image_lookup(pq, lookup, NULL);
    struct nvg_hz *qh = nvg_pq_hazards_lock(pq);
    CHECK(nvg_hz_add_image(qh, 401, 1, 1, NVG_LAYOUT_UNDEFINED) == 0 && nvg_hz_add_buffer(qh, 402) == 0, "register");
    nvg_pq_hazards_unlock(pq);
    struct nvg_cb *h1 = nvg_cb_create(cq);
    struct nvg_hz_image_barrier ib[4];
    struct nvg_hz_barriers hb = { .image = ib, .image_cap = 4 };
    struct nvg_hz_use rt = { 401, 0, 1, 0, 1, NVG_STAGE_COLOR_ATTACHMENT_OUT, NVG_ACCESS_COLOR_ATTACHMENT_WRITE,
                             NVG_LAYOUT_COLOR_ATTACHMENT };
    struct nvg_hz_use w = { 402, 0, 0, 0, 0, NVG_STAGE_COMPUTE_SHADER, NVG_ACCESS_SHADER_WRITE, 0 };
    struct nvg_hz_use rd = { 402, 0, 0, 0, 0, NVG_STAGE_FRAGMENT_SHADER, NVG_ACCESS_SHADER_READ, 0 };
    CHECK(nvg_hz_point(nvg_cb_hazards(h1), &w, 1, &hb) == 0 && nvg_cb_barrier(h1, &hb) == 0 && nbarriers == 0, "no barrier");
    CHECK(nvg_hz_point(nvg_cb_hazards(h1), &rt, 1, &hb) == 0 && hb.image_count == 0, "first layout deferred");
    struct nvg_hz_use both[2] = { rt, rd };
    CHECK(nvg_hz_point(nvg_cb_hazards(h1), both, 2, &hb) == 0 && nvg_cb_barrier(h1, &hb) == 0 && nbarriers == 1 &&
          last_barrier_cb == nvg_cb_vk(h1) && last_dep.memoryBarrierCount == 1 && last_dep.imageMemoryBarrierCount == 0,
          "in-buffer barrier (compute write -> fragment read)");
    nvg_cb_commit(h1);
    nvg_cb_wait_scheduled(h1);
    CHECK(nbarriers == 2 && last_barrier_cb != nvg_cb_vk(h1) && last_dep.imageMemoryBarrierCount == 1 &&
          last_img.oldLayout == VK_IMAGE_LAYOUT_UNDEFINED && last_img.newLayout == VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL &&
          last_img.image == (VkImage)(uintptr_t)0x401 && last_dep.memoryBarrierCount == 0, "prologue transition");
    CHECK(subs[nsubs - 1].ncbs == 2 && subs[nsubs - 1].cb == nvg_cb_vk(h1), "prologue runs first in the same submit");
    reach(10);
    nvg_cb_wait_completed(h1);
    nvg_cb_release(h1);
    /* a command buffer using a resource the queue no longer knows ends with an error and is not submitted */
    struct nvg_cb *h2 = nvg_cb_create(cq);
    CHECK(nvg_hz_point(nvg_cb_hazards(h2), &w, 1, &hb) == 0, "uses 402");
    qh = nvg_pq_hazards_lock(pq); nvg_hz_remove(qh, 402); nvg_pq_hazards_unlock(pq);
    int before = submitted_count();
    nvg_cb_commit(h2);
    nvg_cb_wait_completed(h2);
    CHECK(nvg_cb_status(h2) == NVG_CB_ERROR && submitted_count() == before, "removed resource: error, not submitted");
    nvg_cb_release(h2);
    /* the physical timeline did not advance for it, so the next command buffer still gets value 11 */
    struct nvg_cb *h3 = nvg_cb_create(cq);
    nvg_cb_commit(h3);
    nvg_cb_wait_scheduled(h3);
    CHECK(subs[nsubs - 1].pval == 11 && subs[nsubs - 1].ncbs == 1, "next physical value %llu",
          (unsigned long long)subs[nsubs - 1].pval);
    reach(11);
    nvg_cb_wait_completed(h3);
    nvg_cb_release(h3);

    /* 6. device lost while waiting: everything in flight ends with NVG_CB_ERROR, later creates fail */
    int base_subs = submitted_count();
    struct nvg_cb *l1 = nvg_cb_create(cq), *l2 = nvg_cb_create(cq);
    nvg_cb_commit(l1); nvg_cb_commit(l2);
    spin_until_submitted(base_subs + 2);
    pthread_mutex_lock(&mu); wait_result = VK_ERROR_DEVICE_LOST; pthread_cond_broadcast(&cv); pthread_mutex_unlock(&mu);
    nvg_cb_wait_completed(l1); nvg_cb_wait_completed(l2);
    CHECK(nvg_cb_status(l1) == NVG_CB_ERROR && nvg_cb_error(l2) == VK_ERROR_DEVICE_LOST, "lost");
    CHECK(nvg_pq_lost(pq) && !nvg_cb_create(cq), "no new command buffers on a lost device");
    nvg_cb_release(l1); nvg_cb_release(l2);

    nvg_cq_destroy(cq);
    nvg_pq_destroy(pq);
    CHECK(sem_destroyed == 2 && pools_destroyed == pools, "cleanup: sems %d, pools %d/%d", sem_destroyed, pools_destroyed, pools);

    /* 7. device lost at submit: the batch completes with the error without reaching the GPU */
    wait_result = VK_SUCCESS; submit_result = VK_ERROR_DEVICE_LOST; nsubs = 0;
    pq = nvg_pq_create(dev, &fns, q, 0, 0, &vr);
    cq = nvg_cq_create(pq, 0, &vr);
    struct nvg_cb *s = nvg_cb_create(cq);
    nvg_cb_commit(s);
    nvg_cb_wait_completed(s);
    CHECK(nvg_cb_status(s) == NVG_CB_ERROR && nsubs == 0 && nvg_pq_lost(pq), "submit lost");
    nvg_cb_release(s);
    nvg_cq_destroy(cq);
    nvg_pq_destroy(pq);

    printf("nvg_queue: %d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
