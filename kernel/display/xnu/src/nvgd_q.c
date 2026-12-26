/*
 * NVGDisplay (D1): the NVKMS worker queue (see nvgd_q.h).
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include "nvgd_q.h"
#include "nvxnu_kpi.h"

static void worker(void *arg)
{
    nvgd_q_t *q = arg;

    nvxnu_kpi_spin_lock(q->lock);
    q->tid = nvxnu_kpi_thread_id();
    nvxnu_kpi_wakeup(&q->tid, 0);  /* nvgd_q_init waits until the thread is known */
    for (;;) {
        nvgd_q_item_t *it;

        while (q->head == (nvgd_q_item_t *)0 && !q->stopping)
            (void)nvxnu_kpi_spin_sleep(q->lock, q, 0);
        if (q->head == (nvgd_q_item_t *)0)  /* stopping and nothing left */
            break;
        it = q->head;
        q->head = it->next;
        if (q->head == (nvgd_q_item_t *)0)
            q->tail = (nvgd_q_item_t *)0;
        it->next = (nvgd_q_item_t *)0;
        it->queued = 0;  /* as nv_kthread_q: the item may be scheduled again from its own callback */
        nvxnu_kpi_spin_unlock(q->lock);
        it->fn(it->arg);
        nvxnu_kpi_spin_lock(q->lock);
    }
    q->running = 0;
    nvxnu_kpi_wakeup(&q->running, 0);
    nvxnu_kpi_spin_unlock(q->lock);
}

int nvgd_q_init(nvgd_q_t *q)
{
    q->head = q->tail = (nvgd_q_item_t *)0;
    q->stopping = 0;
    q->tid = 0;
    q->lock = nvxnu_kpi_spin_alloc();
    if (q->lock == (void *)0)
        return -1;
    q->running = 1;
    if (nvxnu_kpi_thread_start(worker, q) != 0) {
        q->running = 0;
        nvxnu_kpi_spin_free(q->lock);
        q->lock = (void *)0;
        return -1;
    }
    nvxnu_kpi_spin_lock(q->lock);
    while (q->tid == 0)
        (void)nvxnu_kpi_spin_sleep(q->lock, &q->tid, 0);
    nvxnu_kpi_spin_unlock(q->lock);
    return 0;
}

void nvgd_q_item_init(nvgd_q_item_t *item, nvgd_q_fn_t *fn, void *arg)
{
    item->next = (nvgd_q_item_t *)0;
    item->fn = fn;
    item->arg = arg;
    item->queued = 0;
}

int nvgd_q_schedule(nvgd_q_t *q, nvgd_q_item_t *item)
{
    int queued = 0;

    nvxnu_kpi_spin_lock(q->lock);
    if (!item->queued && !(q->stopping && !q->running)) {
        item->queued = 1;
        item->next = (nvgd_q_item_t *)0;
        if (q->tail != (nvgd_q_item_t *)0)
            q->tail->next = item;
        else
            q->head = item;
        q->tail = item;
        queued = 1;
    }
    nvxnu_kpi_spin_unlock(q->lock);
    if (queued)
        nvxnu_kpi_wakeup(q, 1);
    return queued;
}

int nvgd_q_on_worker(const nvgd_q_t *q)
{
    return q->tid != 0 && q->tid == nvxnu_kpi_thread_id();
}

struct flush_mark {
    nvgd_q_t     *q;
    nvgd_q_item_t item;
    int           done;
};

static void flush_mark_fn(void *arg)
{
    struct flush_mark *m = arg;

    nvxnu_kpi_spin_lock(m->q->lock);
    m->done = 1;
    nvxnu_kpi_wakeup(&m->done, 0);
    nvxnu_kpi_spin_unlock(m->q->lock);
}

static void flush_once(nvgd_q_t *q)
{
    struct flush_mark m;

    m.q = q;
    m.done = 0;
    nvgd_q_item_init(&m.item, flush_mark_fn, &m);
    if (!nvgd_q_schedule(q, &m.item))
        return;
    nvxnu_kpi_spin_lock(q->lock);
    while (!m.done)
        (void)nvxnu_kpi_spin_sleep(q->lock, &m.done, 0);
    nvxnu_kpi_spin_unlock(q->lock);
}

void nvgd_q_flush(nvgd_q_t *q)
{
    /* Twice, as nv_kthread_q_flush: an item that was running when the first mark was queued may have queued itself
     * again behind it. */
    flush_once(q);
    flush_once(q);
}

void nvgd_q_stop(nvgd_q_t *q)
{
    if (q->lock == (void *)0)
        return;
    nvxnu_kpi_spin_lock(q->lock);
    q->stopping = 1;
    nvxnu_kpi_wakeup(q, 1);
    while (q->running)
        (void)nvxnu_kpi_spin_sleep(q->lock, &q->running, 0);
    nvxnu_kpi_spin_unlock(q->lock);
    nvxnu_kpi_spin_free(q->lock);
    q->lock = (void *)0;
}
