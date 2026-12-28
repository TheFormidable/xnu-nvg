// SPDX-License-Identifier: GPL-3.0-only
// ukc: kthreads and workqueues (ukc/workqueue.h).
#include "ukc_internal.h"

void ukc_task_register(struct task_struct *t);
void ukc_task_unregister(struct task_struct *t);

/* ---- kthreads ------------------------------------------------------------------------------------------------ */
struct ukc_kthread {
    struct task_struct task;
    int              (*fn)(void *data);
    void              *data;
    int                should_stop;
    int                ret;
    struct completion  exited;
};

static void kthread_trampoline(void *arg)
{
    struct ukc_kthread *k = arg;
    ukc_task_register(&k->task);
    /* as Linux: the new thread sleeps until its creator wakes it (or stops it) */
    schedule();
    if (!READ_ONCE(k->should_stop)) k->ret = k->fn(k->data);
    else k->ret = -EINTR;
    ukc_task_unregister(&k->task);
    complete(&k->exited);
}

struct task_struct *kthread_create_on_node(int (*fn)(void *data), void *data, int node, const char *fmt, ...)
{
    struct ukc_kthread *k;
    va_list ap;
    (void)node;
    might_sleep();
    k = kzalloc(sizeof(*k), GFP_KERNEL);
    if (!k) return ERR_PTR(-ENOMEM);
    k->task.__state = TASK_UNINTERRUPTIBLE;
    k->task.flags = PF_KTHREAD;
    k->task.cred = k->task.real_cred = &k->task.ukc_cred;
    k->task.ukc_kthread = k;
    atomic_set(&k->task.ukc_usage, 1);
    va_start(ap, fmt);
    vsnprintf(k->task.comm, sizeof(k->task.comm), fmt, ap);
    va_end(ap);
    k->fn = fn;
    k->data = data;
    init_completion(&k->exited);
    if (nvxnu_kpi_thread_start(kthread_trampoline, k) != 0) {
        kfree(k);
        return ERR_PTR(-ENOMEM);
    }
    return &k->task;
}

bool kthread_should_stop(void)
{
    struct task_struct *t = current;
    return t->ukc_kthread && READ_ONCE(t->ukc_kthread->should_stop);
}

int kthread_stop(struct task_struct *t)
{
    struct ukc_kthread *k = t->ukc_kthread;
    int ret;
    might_sleep();
    if (WARN_ON(!k)) return -EINVAL;
    WRITE_ONCE(k->should_stop, 1);
    smp_mb();
    wake_up_process(t);
    wait_for_completion(&k->exited);
    ret = k->ret;
    kfree(k);
    return ret;
}

void kthread_bind(struct task_struct *k, unsigned int cpu) { (void)k; (void)cpu; WARN_ONCE(1, "ukc: kthread_bind has no XNU KPI\n"); }

int set_cpus_allowed_ptr(struct task_struct *p, const struct cpumask *mask)
{
    (void)p;
    /* XNU gives kexts no thread affinity KPI. Allowing every online CPU is the default, so that request is met;
     * a narrower set cannot be, and says so. */
    return cpumask_subset(cpu_online_mask, mask) ? 0 : -ENOSYS;
}

/* ---- workqueues: one ordered worker thread each -------------------------------------------------------------- */
struct workqueue_struct {
    char               name[32];
    spinlock_t         lock;
    struct list_head   pending;
    struct task_struct *worker;
    struct work_struct *running;
    unsigned long      seq_done;      /* works completed, for flush */
    unsigned long      seq_queued;
    wait_queue_head_t  idle;          /* woken after every work */
    int                stopping;
};

struct workqueue_struct *system_wq;
struct workqueue_struct *system_percpu_wq;
struct workqueue_struct *system_unbound_wq;

static int worker_main(void *arg)
{
    struct workqueue_struct *wq = arg;
    for (;;) {
        struct work_struct *w = NULL;
        unsigned long f;
        set_current_state(TASK_UNINTERRUPTIBLE);
        spin_lock_irqsave(&wq->lock, f);
        if (!list_empty(&wq->pending)) {
            w = list_first_entry(&wq->pending, struct work_struct, entry);
            list_del_init(&w->entry);
            clear_bit(WORK_STRUCT_PENDING_BIT, &w->data);
            wq->running = w;
        }
        spin_unlock_irqrestore(&wq->lock, f);
        if (!w) {
            if (kthread_should_stop()) { __set_current_state(TASK_RUNNING); break; }
            schedule();
            continue;
        }
        __set_current_state(TASK_RUNNING);
        w->func(w);
        spin_lock_irqsave(&wq->lock, f);
        wq->running = NULL;
        wq->seq_done++;
        spin_unlock_irqrestore(&wq->lock, f);
        wake_up_all(&wq->idle);
    }
    return 0;
}

struct workqueue_struct *alloc_workqueue(const char *fmt, unsigned int flags, int max_active, ...)
{
    struct workqueue_struct *wq = kzalloc(sizeof(*wq), GFP_KERNEL);
    va_list ap;
    (void)flags; (void)max_active;
    if (!wq) return NULL;
    va_start(ap, max_active);
    vsnprintf(wq->name, sizeof(wq->name), fmt, ap);
    va_end(ap);
    spin_lock_init(&wq->lock);
    INIT_LIST_HEAD(&wq->pending);
    init_waitqueue_head(&wq->idle);
    wq->worker = kthread_create(worker_main, wq, "%s", wq->name);
    if (IS_ERR(wq->worker)) { kfree(wq); return NULL; }
    wake_up_process(wq->worker);
    return wq;
}

void flush_workqueue(struct workqueue_struct *wq)
{
    unsigned long f, target;
    might_sleep();
    spin_lock_irqsave(&wq->lock, f);
    target = wq->seq_queued;
    spin_unlock_irqrestore(&wq->lock, f);
    wait_event(wq->idle, ({ unsigned long __f, __d; spin_lock_irqsave(&wq->lock, __f); __d = wq->seq_done;
                            spin_unlock_irqrestore(&wq->lock, __f); (long)(__d - target) >= 0; }));
}

void destroy_workqueue(struct workqueue_struct *wq)
{
    flush_workqueue(wq);
    kthread_stop(wq->worker);
    kfree(wq);
}

bool queue_work_on(int cpu, struct workqueue_struct *wq, struct work_struct *w)
{
    unsigned long f;
    (void)cpu;
    if (test_and_set_bit(WORK_STRUCT_PENDING_BIT, &w->data)) return false;
    spin_lock_irqsave(&wq->lock, f);
    w->ukc_wq = wq;
    list_add_tail(&w->entry, &wq->pending);
    wq->seq_queued++;
    spin_unlock_irqrestore(&wq->lock, f);
    wake_up_process(wq->worker);
    return true;
}

void delayed_work_timer_fn(struct timer_list *t)
{
    struct delayed_work *dw = from_timer(dw, t, timer);
    struct workqueue_struct *wq = dw->wq;
    unsigned long f;
    spin_lock_irqsave(&wq->lock, f);
    dw->work.ukc_wq = wq;
    list_add_tail(&dw->work.entry, &wq->pending);
    wq->seq_queued++;
    spin_unlock_irqrestore(&wq->lock, f);
    wake_up_process(wq->worker);
}

bool queue_delayed_work_on(int cpu, struct workqueue_struct *wq, struct delayed_work *dw, unsigned long delay)
{
    (void)cpu;
    if (test_and_set_bit(WORK_STRUCT_PENDING_BIT, &dw->work.data)) return false;
    dw->wq = wq;
    if (delay == 0) {
        unsigned long f;
        spin_lock_irqsave(&wq->lock, f);
        dw->work.ukc_wq = wq;
        list_add_tail(&dw->work.entry, &wq->pending);
        wq->seq_queued++;
        spin_unlock_irqrestore(&wq->lock, f);
        wake_up_process(wq->worker);
        return true;
    }
    mod_timer(&dw->timer, ukc_jiffies() + delay);
    return true;
}

/* Removes a pending work from its queue; true when it was pending (queued or timer armed). */
static bool work_unqueue(struct work_struct *w)
{
    struct workqueue_struct *wq = w->ukc_wq;
    bool was = false;
    unsigned long f;
    if (wq) {
        spin_lock_irqsave(&wq->lock, f);
        if (!list_empty(&w->entry)) { list_del_init(&w->entry); wq->seq_done++; was = true; }
        spin_unlock_irqrestore(&wq->lock, f);
    }
    return was;
}

static void work_wait_idle(struct work_struct *w)
{
    struct workqueue_struct *wq = w->ukc_wq;
    if (!wq) return;
    wait_event(wq->idle, ({ unsigned long __f; bool __r; spin_lock_irqsave(&wq->lock, __f); __r = wq->running != w;
                            spin_unlock_irqrestore(&wq->lock, __f); __r; }));
}

bool cancel_work_sync(struct work_struct *w)
{
    bool was = work_unqueue(w);
    clear_bit(WORK_STRUCT_PENDING_BIT, &w->data);
    work_wait_idle(w);
    return was;
}

bool cancel_delayed_work(struct delayed_work *dw)
{
    bool was = timer_delete(&dw->timer) != 0;
    was = work_unqueue(&dw->work) || was;
    if (was) clear_bit(WORK_STRUCT_PENDING_BIT, &dw->work.data);
    return was;
}

bool cancel_delayed_work_sync(struct delayed_work *dw)
{
    bool was = cancel_delayed_work(dw);
    clear_bit(WORK_STRUCT_PENDING_BIT, &dw->work.data);
    work_wait_idle(&dw->work);
    return was;
}

bool mod_delayed_work_on(int cpu, struct workqueue_struct *wq, struct delayed_work *dw, unsigned long delay)
{
    bool was = cancel_delayed_work(dw);
    queue_delayed_work_on(cpu, wq, dw, delay);
    return was;
}

bool flush_work(struct work_struct *w)
{
    struct workqueue_struct *wq = w->ukc_wq;
    bool waited = false;
    if (!wq) return false;
    might_sleep();
    while (work_pending(w) || ({ unsigned long __f; bool __r; spin_lock_irqsave(&wq->lock, __f);
                                 __r = wq->running == w; spin_unlock_irqrestore(&wq->lock, __f); __r; })) {
        waited = true;
        wait_event_timeout(wq->idle, !work_pending(w), 1);
    }
    return waited;
}

bool flush_delayed_work(struct delayed_work *dw)
{
    if (timer_delete(&dw->timer)) {
        clear_bit(WORK_STRUCT_PENDING_BIT, &dw->work.data);
        queue_work(dw->wq, &dw->work);
    }
    return flush_work(&dw->work);
}

int ukc_workqueue_init(void)
{
    system_wq = alloc_workqueue("ukc-events", 0, 0);
    if (!system_wq) return -ENOMEM;
    system_percpu_wq = system_unbound_wq = system_wq;
    return 0;
}

void ukc_workqueue_exit(void)
{
    if (system_wq) destroy_workqueue(system_wq);
    system_wq = system_percpu_wq = system_unbound_wq = NULL;
}
