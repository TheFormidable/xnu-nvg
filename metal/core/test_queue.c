/* SPDX-License-Identifier: GPL-3.0-only */
/* Host tests of nvg_queue.c. No GPU: a double of the Vulkan entry points records what nvg-core asks of the driver
 * and lets the test decide when a timeline value is reached. This checks submission order, batching, enqueue order,
 * handlers, waits, recycling and device loss; it says nothing about the GPU itself (that is the job of MetalTest on
 * the RTX 5050). */
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "nvg_queue.h"

static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

/* ---- API double ---- */
#define MAXSEM 32
#define MAXSUB 256
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t cv = PTHREAD_COND_INITIALIZER;
static uint64_t sem_val[MAXSEM + 1];
static int nsem, sem_destroyed, pools, pools_destroyed, begins, ends, resets;
static VkResult submit_result = VK_SUCCESS, wait_result = VK_SUCCESS;
static int submit_calls;
struct rec { VkCommandBuffer cb; uint64_t lval, pval; uint32_t nwaits, nsignals, ncbs;
             VkSemaphoreSubmitInfo w[4], sg[6]; int done; };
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
static void d_DestroySemaphore(VkDevice d, VkSemaphore s, const VkAllocationCallbacks *a) { (void)d; (void)s; (void)a; pthread_mutex_lock(&mu); sem_destroyed++; pthread_mutex_unlock(&mu); }
static VkResult d_GetSemaphoreCounterValue(VkDevice d, VkSemaphore s, uint64_t *v)
{
    (void)d; pthread_mutex_lock(&mu); *v = sem_val[(uintptr_t)s]; pthread_mutex_unlock(&mu); return VK_SUCCESS;
}
static int wait_met(const VkSemaphoreWaitInfo *wi)
{
    int any = (wi->flags & VK_SEMAPHORE_WAIT_ANY_BIT) != 0, met = 0;
    for (uint32_t i = 0; i < wi->semaphoreCount; i++) met += sem_val[(uintptr_t)wi->pSemaphores[i]] >= wi->pValues[i];
    return any ? met > 0 : met == (int)wi->semaphoreCount;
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
        if (wait_met(wi)) break;
        if (pthread_cond_timedwait(&cv, &mu, &ts)) { pthread_mutex_unlock(&mu); return VK_TIMEOUT; }
    }
    pthread_mutex_unlock(&mu);
    return VK_SUCCESS;
}
static int host_signals;
static VkResult d_SignalSemaphore(VkDevice d, const VkSemaphoreSignalInfo *si)
{
    (void)d;
    pthread_mutex_lock(&mu);
    VkResult r = sem_val[(uintptr_t)si->semaphore] < si->value ? VK_SUCCESS : VK_ERROR_VALIDATION_FAILED_EXT;
    if (r == VK_SUCCESS) { sem_val[(uintptr_t)si->semaphore] = si->value; host_signals++; }
    pthread_cond_broadcast(&cv);
    pthread_mutex_unlock(&mu);
    return r;
}
/* timestamps: two per command buffer; the double "writes" 1000 + query index */
static int qpools_made, qpools_destroyed, ts_writes, ts_resets;
static VkResult d_CreateQueryPool(VkDevice d, const VkQueryPoolCreateInfo *ci, const VkAllocationCallbacks *a, VkQueryPool *p)
{
    (void)d; (void)a;
    if (ci->queryType != VK_QUERY_TYPE_TIMESTAMP) return VK_ERROR_FEATURE_NOT_PRESENT;
    pthread_mutex_lock(&mu); *p = (VkQueryPool)(uintptr_t)(7000 + ++qpools_made); pthread_mutex_unlock(&mu);
    return VK_SUCCESS;
}
static void d_DestroyQueryPool(VkDevice d, VkQueryPool p, const VkAllocationCallbacks *a) { (void)d; (void)p; (void)a; qpools_destroyed++; }
static void d_CmdResetQueryPool(VkCommandBuffer c, VkQueryPool p, uint32_t first, uint32_t n) { (void)c; (void)p; (void)first; (void)n; ts_resets++; }
static void d_CmdWriteTimestamp2(VkCommandBuffer c, VkPipelineStageFlags2 st, VkQueryPool p, uint32_t q) { (void)c; (void)st; (void)p; (void)q; ts_writes++; }
static VkResult d_GetQueryPoolResults(VkDevice d, VkQueryPool p, uint32_t first, uint32_t n, size_t sz, void *data,
                                      VkDeviceSize stride, VkQueryResultFlags f)
{
    (void)d; (void)p; (void)sz; (void)f;
    for (uint32_t i = 0; i < n; i++) *(uint64_t *)((char *)data + i * stride) = 1000 + first + i;
    return VK_SUCCESS;
}
static const struct nvg_vk_sync_fns sfns = { d_SignalSemaphore, d_CreateQueryPool, d_DestroyQueryPool, d_CmdResetQueryPool,
                                             d_CmdWriteTimestamp2, d_GetQueryPoolResults };
/* the double's GPU: runs the recorded submissions in order while their waits are met, applying their signals */
static int gpu_run(void)
{
    int n = 0;
    pthread_mutex_lock(&mu);
    for (int i = 0; i < nsubs; i++) {
        if (subs[i].done) continue;
        int ok = 1;
        for (uint32_t k = 0; k < subs[i].nwaits && k < 4; k++)
            if (sem_val[(uintptr_t)subs[i].w[k].semaphore] < subs[i].w[k].value) ok = 0;
        if (!ok) break;
        for (uint32_t k = 0; k < subs[i].nsignals && k < 6; k++) {
            uint64_t *v = &sem_val[(uintptr_t)subs[i].sg[k].semaphore];
            if (subs[i].sg[k].value <= *v) fails++, printf("FAIL: signal %llu not above %llu (Vulkan)\n",
                                                           (unsigned long long)subs[i].sg[k].value, (unsigned long long)*v);
            *v = subs[i].sg[k].value;
        }
        subs[i].done = 1; n++;
    }
    pthread_cond_broadcast(&cv);
    pthread_mutex_unlock(&mu);
    return n;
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
            int last = ns >= 2 && s[i].pSignalSemaphoreInfos[ns - 1].semaphore == (VkSemaphore)(uintptr_t)1;
            struct rec r = { nc ? s[i].pCommandBufferInfos[nc - 1].commandBuffer : VK_NULL_HANDLE,
                             last ? s[i].pSignalSemaphoreInfos[ns - 2].value : 0, last ? s[i].pSignalSemaphoreInfos[ns - 1].value : 0,
                             s[i].waitSemaphoreInfoCount, ns, nc, { { 0 } }, { { 0 } }, 0 };
            for (uint32_t k = 0; k < r.nwaits && k < 4; k++) r.w[k] = s[i].pWaitSemaphoreInfos[k];
            for (uint32_t k = 0; k < ns && k < 6; k++) r.sg[k] = s[i].pSignalSemaphoreInfos[k];
            subs[nsubs++] = r;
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
static VkResult d_ResetCommandPool(VkDevice d, VkCommandPool p, VkCommandPoolResetFlags f) { (void)d; (void)p; (void)f; resets++; return VK_SUCCESS; }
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
                                       d_CmdPipelineBarrier2, d_ResetCommandPool };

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
static int notes_lost, last_status = -1;
static void record_status(void *ctx, struct nvg_cb *cb) { (void)ctx; last_status = nvg_cb_status(cb); }
static void note(void *ctx, int status)
{
    struct log *l = ctx;
    pthread_mutex_lock(&l->mu); if (!status) l->n++; pthread_mutex_unlock(&l->mu);
}
static void note_lost(void *ctx, int status) { (void)ctx; if (status == -1) notes_lost++; }
static int notes_seen(struct log *l) { pthread_mutex_lock(&l->mu); int n = l->n; pthread_mutex_unlock(&l->mu); return n; }
static void on_done(void *ctx, struct nvg_cb *cb) { logit(ctx, "C", cb); }

struct maker { struct nvg_cq *cq; struct nvg_cb *cb; atomic_int done; };
static void *make_cb(void *a) { struct maker *m = a; m->cb = nvg_cb_create(m->cq); atomic_store(&m->done, 1); return NULL; }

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
    struct nvg_timeline ev = { (VkSemaphore)(uintptr_t)9, 5, 0 };   /* 5 already pending: the wait can go */
    CHECK(nvg_cb_wait_event(e, &ev, 5, 0) == 0 && nvg_cb_signal_event(e, &ev, 6) == 0, "events");
    CHECK(nvg_cb_parts(e) == 1, "a wait then a signal with nothing between: one part");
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
    CHECK(nvg_pq_lost(pq), "queue marked lost");
    {   /* after the loss a command buffer is still made and completes with the error, never reaching the GPU */
        int before = submitted_count();
        struct nvg_cb *l3 = nvg_cb_create(cq);
        CHECK(l3 != NULL, "a command buffer is made on a lost device");
        if (l3) {
            nvg_cb_commit(l3);
            nvg_cb_wait_completed(l3);
            CHECK(nvg_cb_status(l3) == NVG_CB_ERROR && nvg_cb_error(l3) == VK_ERROR_DEVICE_LOST && submitted_count() == before,
                  "post-loss command buffer: error DEVICE_LOST, nothing submitted");
            nvg_cb_release(l3);
        }
    }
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

    /* 8. events (package "sincronización"): parts, holds that do not stop other queues, Metal's growing value, the
     * watcher (notifications, foreign timelines), GPU and kernel times */
    submit_result = VK_SUCCESS; wait_result = VK_SUCCESS;
    pthread_mutex_lock(&mu); nsubs = 0; memset(sem_val, 0, sizeof sem_val); nsem = 0; pthread_mutex_unlock(&mu);
    pq = nvg_pq_create(dev, &fns, q, 0, 0, &vr);                       /* semaphore 1: physical timeline */
    CHECK(nvg_pq_signal(pq, &(struct nvg_timeline){ (VkSemaphore)(uintptr_t)3, 0, 0 }, 1) == -1, "no host signal before set_sync");
    CHECK(nvg_pq_set_sync(pq, &sfns, 64) == 0, "set_sync");            /* semaphore 2: the watcher's wake */
    struct nvg_cq *q1 = nvg_cq_create(pq, 0, &vr), *q2 = nvg_cq_create(pq, 0, &vr);   /* 3, 4 */
    VkSemaphore s_e, s_f, s_x;
    VkSemaphoreTypeCreateInfo tci = { VK_STRUCTURE_TYPE_SEMAPHORE_TYPE_CREATE_INFO, NULL, VK_SEMAPHORE_TYPE_TIMELINE, 0 };
    VkSemaphoreCreateInfo sci = { VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO, &tci, 0 };
    d_CreateSemaphore(dev, &sci, NULL, &s_e); d_CreateSemaphore(dev, &sci, NULL, &s_f); d_CreateSemaphore(dev, &sci, NULL, &s_x);
    struct nvg_timeline E = { s_e, 0, 0 }, F = { s_f, 0, 0 }, X = { s_x, 0, 1 };   /* X: foreign (another process) */

    /* 8a. parts: a wait after recorded commands, a command after a signal, each start a part */
    struct nvg_cb *p1 = nvg_cb_create(q1);
    int tsw = ts_writes;
    CHECK(p1 && ts_resets == 1 && tsw == 1, "start timestamp recorded at create (%d, %d)", ts_resets, tsw);
    VkCommandBuffer v0 = nvg_cb_vk(p1);
    CHECK(nvg_cb_wait_event(p1, &E, 1, 0) == 0 && nvg_cb_parts(p1) == 2, "wait after commands: part 2");
    VkCommandBuffer v1 = nvg_cb_vk(p1);
    CHECK(v1 != v0, "the second part records into its own VkCommandBuffer");
    CHECK(nvg_cb_signal_event(p1, &F, 3) == 0 && nvg_cb_parts(p1) == 2, "a signal stays in its part");
    CHECK(nvg_cb_signal_event(p1, &F, 4) == 0 && nvg_cb_parts(p1) == 2, "two signals in a row: one part");
    CHECK(nvg_cb_vk(p1) != v1 && nvg_cb_parts(p1) == 3, "a command after a signal: part 3");
    CHECK(nvg_cb_wait_event(p1, &E, 0, 0) == 0 && nvg_cb_parts(p1) == 3, "a wait for 0 is met by every event");

    /* 8b. p1 waits for E=1, which nothing has signaled: it is held (Committed), and so is q1's next one; q2 goes */
    struct nvg_cb *p2 = nvg_cb_create(q1), *o1 = nvg_cb_create(q2);
    nvg_cb_commit(p1); nvg_cb_commit(p2);
    nvg_cb_commit(o1);
    nvg_cb_wait_scheduled(o1);
    CHECK(nvg_cb_status(o1) == NVG_CB_SCHEDULED, "another queue is not stopped by the hold");
    { struct timespec t = { 0, 20000000 }; nanosleep(&t, NULL); }
    CHECK(nvg_cb_status(p1) == NVG_CB_COMMITTED && nvg_cb_status(p2) == NVG_CB_COMMITTED, "p1 held, p2 behind it");
    nvg_cb_wait_submitted(p1); nvg_cb_wait_submitted(p2);   /* commitAndWaitUntilSubmitted: does not wait for the event */
    CHECK(nvg_cb_status(p1) == NVG_CB_COMMITTED && nvg_cb_status(p2) == NVG_CB_COMMITTED, "held ones count as submitted");
    nvg_cb_wait_placed(p1); nvg_cb_wait_placed(p2);         /* the OpenGL flush: on the submit list is enough */
    CHECK(nvg_cb_status(p2) == NVG_CB_COMMITTED, "placed: returns for held ones too, without the event");
    const uint64_t want_all = nvg_pq_committed(pq);
    CHECK(nvg_pq_wait_retired(pq, want_all, 30000000ull) == -1 && nvg_pq_retired(pq) < want_all,
          "idle wait: still pending while p1 is held, gives up at its limit");
    pthread_mutex_lock(&mu);
    int part1_sent = nsubs >= 2 && subs[0].nwaits == 0 && subs[0].pval == 0;
    int o1_at = nsubs - 1;
    pthread_mutex_unlock(&mu);
    CHECK(part1_sent, "p1's first part (commands before the wait) went to the driver at once");
    uint64_t k0 = 0, k1 = 0;
    nvg_cb_kernel_ns(p1, &k0, &k1);
    CHECK(k0 && !k1, "kernel start of p1 set at its first part, no end yet");
    /* 8c. a host signal releases it; the parts follow in order, then p2 */
    CHECK(nvg_pq_signal(pq, &E, 1) == 0 && host_signals == 1, "host signal (no GPU signal pending: vkSignalSemaphore)");
    CHECK(nvg_pq_signal(pq, &E, 1) == 1, "the same value again changes nothing (Metal)");
    nvg_cb_wait_scheduled(p2);
    pthread_mutex_lock(&mu);
    int ok_order = nsubs == o1_at + 1 + 3 && subs[o1_at + 1].nwaits == 1 && subs[o1_at + 1].w[0].value == 1 &&
                   subs[o1_at + 1].nsignals == 2 && subs[o1_at + 1].sg[0].value == 3 && subs[o1_at + 1].sg[1].value == 4 &&
                   subs[o1_at + 2].pval && subs[o1_at + 3].pval > subs[o1_at + 2].pval;
    pthread_mutex_unlock(&mu);
    CHECK(ok_order, "p1 part 2 (wait E=1, signals F=3,4), part 3 (timelines), then p2 (%d subs)", nsubs);
    CHECK(atomic_load(&F.pending) == 4, "F pending 4 (%llu)", (unsigned long long)atomic_load(&F.pending));
    CHECK(gpu_run() == nsubs, "the double's GPU runs everything");
    CHECK(nvg_pq_wait_retired(pq, want_all, 5000000000ull) == 0 && nvg_pq_retired(pq) >= want_all,
          "idle wait: woken once everything committed before it finished");
    nvg_cb_wait_completed(p1); nvg_cb_wait_completed(p2); nvg_cb_wait_completed(o1);
    uint64_t g0 = 0, g1 = 0;
    nvg_cb_kernel_ns(p1, &k0, &k1);
    CHECK(nvg_cb_gpu_ticks(p1, &g0, &g1) == 0 && g1 == g0 + 1 && k0 && k1 >= k0, "GPU ticks %llu..%llu, kernel %llu..%llu",
          (unsigned long long)g0, (unsigned long long)g1, (unsigned long long)k0, (unsigned long long)k1);
    nvg_cb_release(p1); nvg_cb_release(p2); nvg_cb_release(o1);

    /* 8d. a wait met by a signal of another queue committed later: both go, the signal first */
    struct nvg_cb *wq = nvg_cb_create(q1), *sq = nvg_cb_create(q2);
    nvg_cb_wait_event(wq, &F, 7, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT);
    nvg_cb_commit(wq);
    { struct timespec t = { 0, 10000000 }; nanosleep(&t, NULL); }
    CHECK(nvg_cb_status(wq) == NVG_CB_COMMITTED, "held for F=7");
    int at = submitted_count();
    nvg_cb_signal_event(sq, &F, 7);
    nvg_cb_commit(sq);
    nvg_cb_wait_scheduled(wq);
    pthread_mutex_lock(&mu);
    int sig_first = nsubs == at + 2 && subs[at].nsignals == 3 && subs[at].sg[0].value == 7 && subs[at + 1].nwaits == 1 &&
                    subs[at + 1].w[0].stageMask == VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT;
    pthread_mutex_unlock(&mu);
    CHECK(sig_first, "signal F=7 submitted before the wait for it");
    gpu_run();
    nvg_cb_wait_completed(wq); nvg_cb_wait_completed(sq);
    nvg_cb_release(wq); nvg_cb_release(sq);

    /* 8e. Metal's value only grows: a GPU signal not above the pending value is left out; a host signal while a GPU
     * signal is pending goes through the queue */
    struct nvg_cb *lo = nvg_cb_create(q1);
    nvg_cb_signal_event(lo, &F, 5);          /* F is 7 */
    nvg_cb_commit(lo);
    nvg_cb_wait_scheduled(lo);
    pthread_mutex_lock(&mu); int dropped = subs[nsubs - 1].nsignals == 2; pthread_mutex_unlock(&mu);
    CHECK(dropped, "signal F=5 after 7: left out");
    gpu_run(); nvg_cb_wait_completed(lo); nvg_cb_release(lo);
    struct nvg_cb *hi = nvg_cb_create(q1);
    nvg_cb_signal_event(hi, &F, 9);
    nvg_cb_commit(hi);
    nvg_cb_wait_scheduled(hi);                /* F=9 pending, not run */
    at = submitted_count();
    int hs = host_signals;
    CHECK(nvg_pq_signal(pq, &F, 8) == 1, "host 8 under pending 9: no change");
    CHECK(nvg_pq_signal(pq, &F, 12) == 0 && host_signals == hs && submitted_count() == at + 1, "host 12 after pending 9: in the queue");
    pthread_mutex_lock(&mu); int empty = subs[at].ncbs == 0 && subs[at].nsignals == 1 && subs[at].sg[0].value == 12; pthread_mutex_unlock(&mu);
    CHECK(empty, "an empty submission with the signal");
    gpu_run(); nvg_cb_wait_completed(hi); nvg_cb_release(hi);

    /* 8f. inside one command buffer: signal E=7 then wait E=7 (parts of the same batch) */
    struct nvg_cb *sw = nvg_cb_create(q2);
    nvg_cb_vk(sw);
    nvg_cb_signal_event(sw, &E, 7);
    nvg_cb_wait_event(sw, &E, 7, 0);
    CHECK(nvg_cb_parts(sw) == 2, "signal, wait: two parts");
    nvg_cb_commit(sw);
    nvg_cb_wait_scheduled(sw);
    gpu_run(); nvg_cb_wait_completed(sw);
    CHECK(nvg_cb_status(sw) == NVG_CB_COMPLETED, "self signal then wait");
    nvg_cb_release(sw);

    /* 8g. notifications: one already reached runs at once; one later runs on the watcher when the GPU gets there */
    struct log nl = { PTHREAD_MUTEX_INITIALIZER, 0, { { 0 } } };
    CHECK(nvg_pq_notify(pq, &E, 7, note, &nl) == 0 && notes_seen(&nl) == 1, "reached: called at once");
    struct nvg_cb *ns_ = nvg_cb_create(q1);
    nvg_cb_signal_event(ns_, &E, 20);
    CHECK(nvg_pq_notify(pq, &E, 20, note, &nl) == 0, "notify E=20");
    nvg_cb_commit(ns_);
    nvg_cb_wait_scheduled(ns_);
    { struct timespec t = { 0, 10000000 }; nanosleep(&t, NULL); }
    CHECK(notes_seen(&nl) == 1, "not before the GPU signals");
    gpu_run();
    for (int i = 0; i < 2000 && notes_seen(&nl) < 2; i++) { struct timespec t = { 0, 1000000 }; nanosleep(&t, NULL); }
    CHECK(notes_seen(&nl) == 2, "the watcher ran it");
    nvg_cb_wait_completed(ns_); nvg_cb_release(ns_);

    /* 8h. a foreign timeline (another process signals it): held until its counter gets there, through the watcher */
    struct nvg_cb *fw = nvg_cb_create(q2);
    nvg_cb_wait_event(fw, &X, 2, 0);
    nvg_cb_commit(fw);
    { struct timespec t = { 0, 20000000 }; nanosleep(&t, NULL); }
    CHECK(nvg_cb_status(fw) == NVG_CB_COMMITTED, "held on the foreign wait");
    pthread_mutex_lock(&mu); sem_val[(uintptr_t)s_x] = 2; pthread_cond_broadcast(&cv); pthread_mutex_unlock(&mu);
    nvg_cb_wait_scheduled(fw);
    CHECK(nvg_cb_status(fw) >= NVG_CB_SCHEDULED, "released when the other process signaled");
    gpu_run(); nvg_cb_wait_completed(fw); nvg_cb_release(fw);

    /* 8i. destroying the queue with work that can never go: it ends in error, the pending notification gets -1 */
    struct nvg_cb *never = nvg_cb_create(q1);
    nvg_cb_on_completed(never, record_status, NULL);
    nvg_cb_wait_event(never, &E, 99, 0);
    nvg_cb_commit(never);
    nvg_pq_notify(pq, &E, 99, note_lost, &nl);
    nvg_cb_release(never);
    nvg_pq_destroy_timeline(pq, s_x);
    nvg_cq_destroy(q1); nvg_cq_destroy(q2);
    nvg_pq_destroy(pq);
    CHECK(last_status == NVG_CB_ERROR, "held work ends in error at destroy (%d)", last_status);
    CHECK(notes_lost == 1, "pending notification: -1");
    CHECK(qpools_made == 1 && qpools_destroyed == 1, "one query pool (%d made, %d destroyed)", qpools_made, qpools_destroyed);

    /* 9. Metal's maxCommandBufferCount counts command buffers that are not completed: completed ones the app still
     * holds (autoreleased, its pool not drained yet) give their slot back, so the next create does not wait */
    {
        submit_result = VK_SUCCESS; wait_result = VK_SUCCESS;
        pthread_mutex_lock(&mu); nsubs = 0; memset(sem_val, 0, sizeof sem_val); nsem = 0; pthread_mutex_unlock(&mu);
        pq = nvg_pq_create(dev, &fns, q, 0, 0, &vr);
        cq = nvg_cq_create(pq, 2, &vr);
        struct nvg_cb *h1 = nvg_cb_create(cq), *h2 = nvg_cb_create(cq);
        CHECK(h1 && h2 && nvg_cb_commit(h1) == 0 && nvg_cb_commit(h2) == 0, "two committed in a queue of 2");
        spin_until_submitted(2);
        reach(2);
        nvg_cb_wait_completed(h1); nvg_cb_wait_completed(h2);
        struct maker mk = { cq, NULL, 0 };
        pthread_t th;
        pthread_create(&th, NULL, make_cb, &mk);
        for (int i = 0; i < 2000 && !atomic_load(&mk.done); i++) { struct timespec t = { 0, 1000000 }; nanosleep(&t, NULL); }
        CHECK(atomic_load(&mk.done), "a third create with two completed command buffers still held does not wait");
        nvg_cb_release(h1);   /* if it waited, this lets it go so the test ends */
        pthread_join(th, NULL);
        /* a slot that is not completed is still taken: with mk's and h3 open (never committed), a queue of 2 is full */
        CHECK(mk.cb != NULL, "third command buffer");
        struct nvg_cb *h3 = nvg_cb_create(cq);
        struct maker mk2 = { cq, NULL, 0 };
        pthread_create(&th, NULL, make_cb, &mk2);
        { struct timespec t = { 0, 30000000 }; nanosleep(&t, NULL); }
        CHECK(!atomic_load(&mk2.done), "a create waits while two command buffers are not completed");
        nvg_cb_release(mk.cb);   /* never committed: its slot goes back when it is released */
        pthread_join(th, NULL);
        CHECK(atomic_load(&mk2.done) && mk2.cb, "released uncommitted command buffer frees its slot");
        nvg_cb_release(mk2.cb); nvg_cb_release(h2); nvg_cb_release(h3);
        nvg_cq_destroy(cq);
        nvg_pq_destroy(pq);
    }

    /* C-141: the work finished but its wake-up was lost (the counter is written, nobody is woken): the command buffer
     * completes anyway, within a wait slice, instead of hanging the app */
    {
        submit_result = VK_SUCCESS; wait_result = VK_SUCCESS;
        pthread_mutex_lock(&mu); nsubs = 0; memset(sem_val, 0, sizeof sem_val); nsem = 0; pthread_mutex_unlock(&mu);
        pq = nvg_pq_create(dev, &fns, q, 0, 0, &vr);
        cq = nvg_cq_create(pq, 2, &vr);
        struct nvg_cb *lw = nvg_cb_create(cq);
        CHECK(lw && nvg_cb_commit(lw) == 0, "C-141 commit");
        nvg_cb_wait_scheduled(lw);
        uint64_t pv = nvg_cb_physical_value(lw);
        pthread_mutex_lock(&mu); if (pv > sem_val[1]) sem_val[1] = pv; pthread_mutex_unlock(&mu);   /* no broadcast */
        for (int i = 0; i < 300 && nvg_cb_status(lw) != NVG_CB_COMPLETED; i++) { struct timespec t = { 0, 10000000 }; nanosleep(&t, NULL); }
        CHECK(nvg_cb_status(lw) == NVG_CB_COMPLETED, "C-141: a lost wake-up does not hold the command buffer (value %llu)", (unsigned long long)pv);
        reach(pv);   /* if it hung, this lets the test end */
        nvg_cb_wait_completed(lw);
        nvg_cb_release(lw);
        nvg_cq_destroy(cq);
        nvg_pq_destroy(pq);
    }

    /* C-093: 10 000 command queues made and released, each with a command buffer: every queue's command pools and
     * timeline go with it, nothing piles up on the device */
    {
        submit_result = VK_SUCCESS; wait_result = VK_SUCCESS;
        pthread_mutex_lock(&mu); nsubs = 0; memset(sem_val, 0, sizeof sem_val); nsem = 0; pthread_mutex_unlock(&mu);
        pq = nvg_pq_create(dev, &fns, q, 0, 0, &vr);
        const int p0 = pools, pd0 = pools_destroyed, sd0 = sem_destroyed;
        int sems = 0, ok = 1;
        for (int i = 0; i < 10000 && ok; i++) {
            pthread_mutex_lock(&mu); int n0 = nsem; pthread_mutex_unlock(&mu);
            struct nvg_cq *qq = nvg_cq_create(pq, 0, &vr);
            struct nvg_cb *cc = qq ? nvg_cb_create(qq) : NULL;
            ok &= qq && cc;
            if (cc) nvg_cb_release(cc);
            nvg_cq_destroy(qq);
            pthread_mutex_lock(&mu); sems += nsem - n0; nsem = n0; pthread_mutex_unlock(&mu);   /* the double's ids reused */
        }
        CHECK(ok, "C-093: every queue and command buffer made");
        CHECK(pools - p0 == pools_destroyed - pd0, "C-093: command pools made %d, destroyed %d", pools - p0, pools_destroyed - pd0);
        CHECK(sems == sem_destroyed - sd0, "C-093: timelines made %d, destroyed %d", sems, sem_destroyed - sd0);
        nvg_pq_destroy(pq);
    }

    printf("nvg_queue: %d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
