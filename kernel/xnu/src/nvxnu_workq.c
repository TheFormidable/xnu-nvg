/*
 * XNU layer for NVIDIA's RM (K0e): work queues, run on a kernel thread of their own, and the thread questions.
 * Linux: kernel-open/nvidia/os-interface.c and nv-kthread-q.c (behaviour observed, not copied).
 *
 * Each queue is a FIFO served by one kernel thread that calls rm_execute_work_item for each item, as nv_kthread_q.
 * The global queue (a NULL queue) exists between nvxnu_layer_init and nvxnu_layer_fini; a GPU gets its own queue.
 * A flush waits until every item queued before it has run. The layer's own deferred work (the unlocked ISR bottom
 * half) uses the same queues with items it owns (nvxnu_workq_schedule).
 */
#include "os-interface.h"
#include "nv.h"
#include "nvxnu_internal.h"

void NV_API_CALL rm_execute_work_item(nvidia_stack_t *, void *);

/* An item is either one os_queue_work_item allocated (fn NULL: rm_execute_work_item(data), then freed) or one the
 * caller owns (nvxnu_workq_schedule), which, as an nv_kthread_q_item, is queued at most once at a time. */
static void rm_item(void *data) { rm_execute_work_item(NULL, data); }  /* no alternate stack on x86_64 */

struct os_work_queue {
    void               *lock;      /* kpi spin lock; never held across a sleep except inside spin_sleep */
    nvxnu_work_t       *head, *tail;
    NvU64               queued;    /* items ever queued */
    NvU64               done;      /* items that finished running */
    NvBool              running;   /* the thread is serving the queue */
    NvBool              stopping;
    NvBool              exited;
    NvBool              flush_ongoing;  /* an unload flush is in progress (os_is_queue_flush_ongoing) */
    unsigned long long  thread_id;
};

static struct os_work_queue *global_q;

static NvU64 q_take(struct os_work_queue *q)
{
    int prev = nvxnu_kpi_set_interrupts(0);
    nvxnu_kpi_spin_lock(q->lock);
    return (NvU64)prev;
}

static void q_drop(struct os_work_queue *q, NvU64 prev)
{
    nvxnu_kpi_spin_unlock(q->lock);
    nvxnu_kpi_set_interrupts((int)prev);
}

static void q_thread(void *arg)
{
    struct os_work_queue *q = arg;

    nvxnu_kpi_spin_lock(q->lock);
    q->thread_id = nvxnu_kpi_thread_id();
    q->running = NV_TRUE;
    nvxnu_kpi_wakeup(&q->running, 0);
    for (;;) {
        nvxnu_work_t *w;

        while (q->head == NULL && !q->stopping)
            (void)nvxnu_kpi_spin_sleep(q->lock, &q->head, 0);
        if (q->head == NULL)
            break;  /* stopping, and nothing left */
        w = q->head;
        q->head = w->next;
        if (q->head == NULL)
            q->tail = NULL;
        w->next = NULL;
        w->pending = NV_FALSE;  /* as nv_kthread_q: an item may be rescheduled once it has been taken off */
        nvxnu_kpi_spin_unlock(q->lock);

        if (w->fn == NULL) {
            rm_item(w->data);
            os_free_mem(w);
        } else {
            w->fn(w->data);  /* the owner keeps the item alive until the queue is destroyed */
        }

        nvxnu_kpi_spin_lock(q->lock);
        q->done++;
        nvxnu_kpi_wakeup(&q->done, 0);
    }
    q->running = NV_FALSE;
    q->exited = NV_TRUE;
    nvxnu_kpi_wakeup(&q->exited, 0);
    nvxnu_kpi_spin_unlock(q->lock);  /* the queue may be freed from here on */
}

struct os_work_queue *nvxnu_workq_create(void)
{
    struct os_work_queue *q;

    if (!nvxnu_may_sleep())
        return NULL;
    if (os_alloc_mem((void **)&q, sizeof(*q)) != NV_OK)
        return NULL;
    os_mem_set(q, 0, sizeof(*q));
    q->lock = nvxnu_kpi_spin_alloc();
    if (q->lock == NULL) {
        os_free_mem(q);
        return NULL;
    }
    if (nvxnu_kpi_thread_start(q_thread, q) != 0) {
        nvxnu_kpi_spin_free(q->lock);
        os_free_mem(q);
        return NULL;
    }
    nvxnu_kpi_spin_lock(q->lock);
    while (!q->running && !q->exited)
        (void)nvxnu_kpi_spin_sleep(q->lock, &q->running, 0);
    nvxnu_kpi_spin_unlock(q->lock);
    return q;
}

/* Runs what is queued, then stops the thread and frees the queue, as nv_kthread_q_stop. Thread context. */
void nvxnu_workq_destroy(struct os_work_queue *q)
{
    if (q == NULL)
        return;
    nvxnu_kpi_spin_lock(q->lock);
    q->stopping = NV_TRUE;
    nvxnu_kpi_wakeup(&q->head, 0);
    while (!q->exited)
        (void)nvxnu_kpi_spin_sleep(q->lock, &q->exited, 0);
    nvxnu_kpi_spin_unlock(q->lock);
    nvxnu_kpi_spin_free(q->lock);
    os_free_mem(q);
}

int nvxnu_workq_init(void)
{
    if (global_q == NULL)
        global_q = nvxnu_workq_create();
    return global_q != NULL ? 0 : -1;
}

void nvxnu_workq_fini(void)
{
    nvxnu_workq_destroy(global_q);
    global_q = NULL;
}

NV_STATUS NV_API_CALL os_queue_work_item(struct os_work_queue *queue, void *data)
{
    struct os_work_queue *q = queue ? queue : global_q;
    nvxnu_work_t *w;
    NvU64 s;

    if (q == NULL) {
        nv_printf(NV_DBG_ERRORS, "NVRM: queue is not enabled\n");
        return NV_ERR_NOT_READY;
    }
    if (os_alloc_mem((void **)&w, sizeof(*w)) != NV_OK)  /* atomic-safe: may come from an ISR or a spinlock */
        return NV_ERR_NO_MEMORY;
    w->next = NULL;
    w->fn = NULL;
    w->data = data;
    w->pending = NV_TRUE;

    s = q_take(q);
    if (!q->running || q->stopping) {
        q_drop(q, s);
        os_free_mem(w);
        nv_printf(NV_DBG_ERRORS, "NVRM: queue is not enabled\n");
        return NV_ERR_NOT_READY;
    }
    if (q->tail != NULL)
        q->tail->next = w;
    else
        q->head = w;
    q->tail = w;
    q->queued++;
    nvxnu_kpi_wakeup(&q->head, 0);
    q_drop(q, s);
    return NV_OK;
}

/* nv_kthread_q_schedule_q_item: 1 queued, 0 already pending or the queue is stopping. Any context. */
int nvxnu_workq_schedule(struct os_work_queue *q, nvxnu_work_t *w)
{
    NvU64 s;
    int queued = 0;

    if (q == NULL)
        return 0;
    s = q_take(q);
    if (q->running && !q->stopping && !w->pending) {
        w->next = NULL;
        w->pending = NV_TRUE;
        if (q->tail != NULL)
            q->tail->next = w;
        else
            q->head = w;
        q->tail = w;
        q->queued++;
        nvxnu_kpi_wakeup(&q->head, 0);
        queued = 1;
    }
    q_drop(q, s);
    return queued;
}

NV_STATUS NV_API_CALL os_flush_work_queue(struct os_work_queue *queue, NvBool is_unload)
{
    struct os_work_queue *q = queue ? queue : global_q;
    NvU64 target;

    if (!nvxnu_may_sleep()) {
        nv_printf(NV_DBG_ERRORS, "NVRM: os_flush_work_queue: attempted to execute passive"
                                 "work from an atomic or interrupt context.\n");
        return NV_ERR_ILLEGAL_ACTION;
    }
    if (q == NULL)
        return NV_OK;  /* Linux: nothing to flush when the thread does not exist */

    nvxnu_kpi_spin_lock(q->lock);
    if (q->running && q->thread_id == nvxnu_kpi_thread_id()) {
        /* A work item flushing its own queue would wait for itself forever. */
        nvxnu_kpi_spin_unlock(q->lock);
        nv_printf(NV_DBG_ERRORS, "NVRM: os_flush_work_queue: called from the queue's own thread\n");
        return NV_ERR_ILLEGAL_ACTION;
    }
    q->flush_ongoing = is_unload;
    target = q->queued;
    while (q->done < target && !q->exited)
        (void)nvxnu_kpi_spin_sleep(q->lock, &q->done, 0);
    q->flush_ongoing = NV_FALSE;
    nvxnu_kpi_spin_unlock(q->lock);
    return NV_OK;
}

NvBool NV_API_CALL os_is_queue_flush_ongoing(struct os_work_queue *queue)
{
    struct os_work_queue *q = queue ? queue : global_q;

    return (q != NULL && q->flush_ongoing) ? NV_TRUE : NV_FALSE;
}

/* --- the calling thread ------------------------------------------------------------------------------------------- */

/* Linux gives the pid of the current task, 0 in interrupt context (hard or soft: the timer sections marked atomic
 * stand for softirq, D-K13); a Mach thread id names a thread the same way. */
NV_STATUS NV_API_CALL os_get_current_thread(NvU64 *threadId)
{
    *threadId = (nvxnu_in_isr() || nvxnu_kpi_thread_in_atomic()) ? 0 : (NvU64)nvxnu_kpi_thread_id();
    return NV_OK;
}

NvBool NV_API_CALL os_is_isr(void)
{
    return nvxnu_in_isr() ? NV_TRUE : NV_FALSE;
}

NV_STATUS NV_API_CALL os_schedule(void)
{
    if (nvxnu_may_sleep()) {
        nvxnu_kpi_sleep_ms(1);  /* Linux sleeps one jiffy */
        return NV_OK;
    }
    nv_printf(NV_DBG_ERRORS, "NVRM: os_schedule: Attempted to yield the CPU while in atomic or interrupt context\n");
    return NV_ERR_ILLEGAL_ACTION;
}
