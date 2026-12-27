/* SPDX-License-Identifier: GPL-3.0-only */
/* ukc: workqueues and kthreads (linux/workqueue.h, kthread.h). src/ukc_workqueue.c, src/ukc_kthread.c.
 * A workqueue is one ukc kthread draining a list (ordered, as alloc_ordered_workqueue); system_wq is one of them.
 * Delayed work arms a timer that queues the work. kthread_create starts an XNU kernel thread (nvxnu_kpi_thread_start)
 * that waits for its first wake_up_process before running, as Linux. */
#ifndef UKC_WORKQUEUE_H
#define UKC_WORKQUEUE_H

struct work_struct;
typedef void (*work_func_t)(struct work_struct *work);
struct work_struct {
    unsigned long     data;          /* bit 0: pending */
    struct list_head  entry;
    work_func_t       func;
    struct workqueue_struct *ukc_wq;
};
struct delayed_work {
    struct work_struct work;
    struct timer_list  timer;
    struct workqueue_struct *wq;
    int cpu;
};
struct workqueue_struct;
#define WORK_STRUCT_PENDING_BIT 0
#define WORK_CPU_UNBOUND        NR_CPUS
#define WQ_UNBOUND        (1 << 1)
#define WQ_FREEZABLE      (1 << 2)
#define WQ_MEM_RECLAIM    (1 << 3)
#define WQ_HIGHPRI        (1 << 4)
#define WQ_CPU_INTENSIVE  (1 << 5)
#define WQ_SYSFS          (1 << 6)

#define __WORK_INITIALIZER(n, f) { .data = 0, .entry = LIST_HEAD_INIT((n).entry), .func = (f), .ukc_wq = NULL }
#define DECLARE_WORK(n, f) struct work_struct n = __WORK_INITIALIZER(n, f)
#define INIT_WORK(w, f) do { (w)->data = 0; INIT_LIST_HEAD(&(w)->entry); (w)->func = (f); (w)->ukc_wq = NULL; } while (0)
void delayed_work_timer_fn(struct timer_list *t);
#define INIT_DELAYED_WORK(dw, f) do { INIT_WORK(&(dw)->work, (f)); \
    timer_setup(&(dw)->timer, delayed_work_timer_fn, 0); (dw)->wq = NULL; (dw)->cpu = 0; } while (0)
#define to_delayed_work(w) container_of(w, struct delayed_work, work)
static inline bool work_pending(struct work_struct *w) { return test_bit(WORK_STRUCT_PENDING_BIT, &w->data); }
#define delayed_work_pending(dw) work_pending(&(dw)->work)

extern struct workqueue_struct *system_wq;
extern struct workqueue_struct *system_percpu_wq;
extern struct workqueue_struct *system_unbound_wq;
struct workqueue_struct *alloc_workqueue(const char *fmt, unsigned int flags, int max_active, ...) __printf(1, 4);
#define alloc_ordered_workqueue(fmt, flags, ...) alloc_workqueue(fmt, (flags) | WQ_UNBOUND, 1, ##__VA_ARGS__)
void destroy_workqueue(struct workqueue_struct *wq);
void flush_workqueue(struct workqueue_struct *wq);
bool queue_work_on(int cpu, struct workqueue_struct *wq, struct work_struct *w);
bool queue_delayed_work_on(int cpu, struct workqueue_struct *wq, struct delayed_work *dw, unsigned long delay);
#define queue_work(wq, w)               queue_work_on(WORK_CPU_UNBOUND, (wq), (w))
#define queue_delayed_work(wq, dw, d)   queue_delayed_work_on(WORK_CPU_UNBOUND, (wq), (dw), (d))
#define schedule_work(w)                queue_work(system_wq, (w))
#define schedule_delayed_work(dw, d)    queue_delayed_work(system_wq, (dw), (d))
bool mod_delayed_work_on(int cpu, struct workqueue_struct *wq, struct delayed_work *dw, unsigned long delay);
#define mod_delayed_work(wq, dw, d)     mod_delayed_work_on(WORK_CPU_UNBOUND, (wq), (dw), (d))
bool cancel_work_sync(struct work_struct *w);
bool cancel_delayed_work(struct delayed_work *dw);
bool cancel_delayed_work_sync(struct delayed_work *dw);
bool flush_work(struct work_struct *w);
bool flush_delayed_work(struct delayed_work *dw);

/* kthreads */
struct task_struct *kthread_create_on_node(int (*fn)(void *data), void *data, int node, const char *fmt, ...)
    __printf(4, 5);
#define kthread_create(fn, data, fmt, ...) kthread_create_on_node((fn), (data), NUMA_NO_NODE, fmt, ##__VA_ARGS__)
#define kthread_run(fn, data, fmt, ...) ({ struct task_struct *__k = kthread_create((fn), (data), fmt, ##__VA_ARGS__); \
    if (!IS_ERR(__k)) { wake_up_process(__k); } __k; })
int  kthread_stop(struct task_struct *k);
bool kthread_should_stop(void);
void kthread_bind(struct task_struct *k, unsigned int cpu);
int  set_cpus_allowed_ptr(struct task_struct *p, const struct cpumask *mask);
#define sched_set_fifo(p)        do { (void)(p); } while (0)
#define sched_set_fifo_low(p)    do { (void)(p); } while (0)
#define sched_set_normal(p, n)   do { (void)(p); (void)(n); } while (0)

#endif
