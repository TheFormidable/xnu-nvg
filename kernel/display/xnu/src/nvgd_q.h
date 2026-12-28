/*
 * NVGDisplay (D1): a single-thread work queue with the behaviour of NVIDIA's nv_kthread_q (kernel-open/common/inc/
 * nv-kthread-q.h), built on NVGRM's nvxnu_kpi.h. Behaviour observed, not copied:
 * - one kernel thread runs the items in the order they were scheduled;
 * - scheduling an item that is already queued does nothing and returns 0 (Linux returns false);
 * - scheduling never blocks and takes only a spin lock, so it is valid from the RM's callback context;
 * - flush returns once every item queued before it has run, including items those items re-queued once;
 * - stop runs what is still queued, then ends the thread.
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */
#ifndef NVGD_Q_H
#define NVGD_Q_H

typedef void nvgd_q_fn_t(void *arg);

typedef struct nvgd_q_item {
    struct nvgd_q_item *next;
    nvgd_q_fn_t        *fn;
    void               *arg;
    int                 queued;   /* under the queue's spin lock */
} nvgd_q_item_t;

typedef struct nvgd_q {
    void          *lock;          /* nvxnu_kpi spin lock */
    nvgd_q_item_t *head, *tail;
    int            stopping;
    int            running;       /* the thread has not returned yet */
    unsigned long long tid;       /* the worker's nvxnu_kpi_thread_id, 0 before it starts */
} nvgd_q_t;

int  nvgd_q_init(nvgd_q_t *q);     /* 0 started */
void nvgd_q_stop(nvgd_q_t *q);     /* runs what is queued, then the thread ends; not from the worker */
void nvgd_q_item_init(nvgd_q_item_t *item, nvgd_q_fn_t *fn, void *arg);
int  nvgd_q_schedule(nvgd_q_t *q, nvgd_q_item_t *item);  /* 1 queued, 0 it already was (or the queue stopped) */
void nvgd_q_flush(nvgd_q_t *q);    /* not from the worker */
int  nvgd_q_on_worker(const nvgd_q_t *q);

#endif
