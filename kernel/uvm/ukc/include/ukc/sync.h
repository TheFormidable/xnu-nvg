/* SPDX-License-Identifier: GPL-3.0-only */
/* ukc: locks and waiting (linux/spinlock.h, rwlock.h, mutex.h, rwsem.h, semaphore.h, completion.h, wait.h,
 * wait_bit.h, rcupdate.h). src/ukc_sync.c.
 *
 * Spinning locks (spinlock_t, rwlock_t) are ukc's own: an atomic word, taken with this CPU's interrupts disabled, so
 * the holder is never preempted (Linux disables preemption; XNU kexts can only get that by disabling interrupts).
 * They never sleep and are statically initialisable, as Linux's.
 *
 * Sleeping locks and waits (mutex, rw_semaphore, semaphore, completion, wait queues, bit waits, schedule) park on a
 * fixed table of XNU spin locks hashed by address (ukc_park_*), created by ukc_init() before nvidia-uvm starts. A
 * sleeper takes its bucket, re-checks its condition and sleeps on the object's address with nvxnu_kpi_spin_sleep;
 * a waker changes the state under the same bucket and calls nvxnu_kpi_wakeup. No lost wakeups, statically
 * initialisable objects, and no allocation in lock/unlock. */
#ifndef UKC_SYNC_H
#define UKC_SYNC_H

struct lock_class_key { int dummy; };
#define lockdep_assert_held(l)          do { (void)(l); } while (0)
#define lockdep_assert_held_write(l)    do { (void)(l); } while (0)
#define lockdep_assert_held_read(l)     do { (void)(l); } while (0)
#define lockdep_assert_irqs_disabled()  do { } while (0)
#define lockdep_set_class(l, k)         do { (void)(l); (void)(k); } while (0)
#define lockdep_off()                   do { } while (0)
#define lockdep_on()                    do { } while (0)
#define SINGLE_DEPTH_NESTING            1

/* ---- spinlock_t ----------------------------------------------------------------------------------------------- */
typedef struct spinlock {
    volatile int  locked;
    unsigned long irq;      /* interrupt state the holder saved (spin_lock/spin_unlock only) */
} spinlock_t;
typedef spinlock_t raw_spinlock_t;
#define __SPIN_LOCK_UNLOCKED(name) { .locked = 0, .irq = 0 }
#define DEFINE_SPINLOCK(name) spinlock_t name = __SPIN_LOCK_UNLOCKED(name)
#define DEFINE_RAW_SPINLOCK(name) DEFINE_SPINLOCK(name)
static inline void spin_lock_init(spinlock_t *l) { l->locked = 0; l->irq = 0; }
#define raw_spin_lock_init spin_lock_init
unsigned long ukc_spin_lock_irqsave(spinlock_t *l);
void ukc_spin_unlock_irqrestore(spinlock_t *l, unsigned long flags);
int  ukc_spin_trylock_irqsave(spinlock_t *l, unsigned long *flags);
static inline void spin_lock(spinlock_t *l)     { unsigned long f = ukc_spin_lock_irqsave(l); l->irq = f; }
static inline void spin_unlock(spinlock_t *l)   { ukc_spin_unlock_irqrestore(l, l->irq); }
static inline int  spin_trylock(spinlock_t *l)  { unsigned long f; if (!ukc_spin_trylock_irqsave(l, &f)) return 0; l->irq = f; return 1; }
#define spin_lock_irqsave(l, f)       do { (f) = ukc_spin_lock_irqsave(l); } while (0)
#define spin_unlock_irqrestore(l, f)  ukc_spin_unlock_irqrestore(l, f)
#define spin_trylock_irqsave(l, f)    ukc_spin_trylock_irqsave(l, &(f))
#define spin_lock_irq(l)              spin_lock(l)
#define spin_unlock_irq(l)            spin_unlock(l)
#define spin_lock_bh(l)               spin_lock(l)
#define spin_unlock_bh(l)             spin_unlock(l)
#define spin_lock_nested(l, s)        spin_lock(l)
#define raw_spin_lock                 spin_lock
#define raw_spin_unlock               spin_unlock
#define raw_spin_lock_irqsave         spin_lock_irqsave
#define raw_spin_unlock_irqrestore    spin_unlock_irqrestore
static inline int spin_is_locked(spinlock_t *l) { return READ_ONCE(l->locked) != 0; }
static inline void spin_unlock_wait(spinlock_t *l) { while (spin_is_locked(l)) cpu_relax(); smp_mb(); }
#define assert_spin_locked(l) WARN_ON(!spin_is_locked(l))

/* ---- rwlock_t: spinning readers/writer, writer waits for readers to drain ------------------------------------- */
typedef struct {
    volatile int  cnt;      /* >0 readers, -1 writer */
    unsigned long irq;
} rwlock_t;
#define __RW_LOCK_UNLOCKED(name) { .cnt = 0, .irq = 0 }
#define DEFINE_RWLOCK(name) rwlock_t name = __RW_LOCK_UNLOCKED(name)
static inline void rwlock_init(rwlock_t *l) { l->cnt = 0; l->irq = 0; }
unsigned long ukc_read_lock_irqsave(rwlock_t *l);
void ukc_read_unlock_irqrestore(rwlock_t *l, unsigned long f);
unsigned long ukc_write_lock_irqsave(rwlock_t *l);
void ukc_write_unlock_irqrestore(rwlock_t *l, unsigned long f);
#define read_lock_irqsave(l, f)       do { (f) = ukc_read_lock_irqsave(l); } while (0)
#define read_unlock_irqrestore(l, f)  ukc_read_unlock_irqrestore(l, f)
#define write_lock_irqsave(l, f)      do { (f) = ukc_write_lock_irqsave(l); } while (0)
#define write_unlock_irqrestore(l, f) ukc_write_unlock_irqrestore(l, f)
static inline void write_lock(rwlock_t *l)   { unsigned long f = ukc_write_lock_irqsave(l); l->irq = f; }
static inline void write_unlock(rwlock_t *l) { ukc_write_unlock_irqrestore(l, l->irq); }
/* read_lock without irqsave is only legal with interrupts already off or in plain thread context; ukc saves per call */
#define read_lock(l)    do { unsigned long __f = ukc_read_lock_irqsave(l); (void)__f; } while (0)
#define read_unlock(l)  ukc_read_unlock_irqrestore(l, 1)

/* ---- mutex ------------------------------------------------------------------------------------------------------ */
struct mutex {
    struct task_struct *owner;
    unsigned int        waiters;
};
#define __MUTEX_INITIALIZER(name) { .owner = NULL, .waiters = 0 }
#define DEFINE_MUTEX(name) struct mutex name = __MUTEX_INITIALIZER(name)
static inline void __mutex_init(struct mutex *m, const char *name, struct lock_class_key *k)
{ (void)name; (void)k; m->owner = NULL; m->waiters = 0; }
#define mutex_init(m) __mutex_init((m), #m, NULL)
static inline void mutex_destroy(struct mutex *m) { WARN_ON(READ_ONCE(m->owner) != NULL); }
void ukc_mutex_lock(struct mutex *m);
int  ukc_mutex_lock_interruptible(struct mutex *m);
int  ukc_mutex_trylock(struct mutex *m);
void ukc_mutex_unlock(struct mutex *m);
#define mutex_lock(m)                ukc_mutex_lock(m)
#define mutex_lock_nested(m, s)      ukc_mutex_lock(m)
#define mutex_lock_interruptible(m)  ukc_mutex_lock_interruptible(m)
#define mutex_lock_killable(m)       ukc_mutex_lock_interruptible(m)
#define mutex_trylock(m)             ukc_mutex_trylock(m)
#define mutex_unlock(m)              ukc_mutex_unlock(m)
static inline bool mutex_is_locked(struct mutex *m) { return READ_ONCE(m->owner) != NULL; }

/* ---- rw_semaphore: sleeping, writer-preferring, downgrade_write ------------------------------------------------- */
struct rw_semaphore {
    long                count;          /* >0 readers, -1 writer, 0 free */
    unsigned int        writers_waiting;
    unsigned int        waiters;
    struct task_struct *owner;          /* writer */
};
#define __RWSEM_INITIALIZER(name) { .count = 0, .writers_waiting = 0, .waiters = 0, .owner = NULL }
#define DECLARE_RWSEM(name) struct rw_semaphore name = __RWSEM_INITIALIZER(name)
static inline void __init_rwsem(struct rw_semaphore *s, const char *name, struct lock_class_key *k)
{ (void)name; (void)k; s->count = 0; s->writers_waiting = 0; s->waiters = 0; s->owner = NULL; }
#define init_rwsem(s) __init_rwsem((s), #s, NULL)
void ukc_down_read(struct rw_semaphore *s);
int  ukc_down_read_trylock(struct rw_semaphore *s);
int  ukc_down_read_killable(struct rw_semaphore *s);
void ukc_up_read(struct rw_semaphore *s);
void ukc_down_write(struct rw_semaphore *s);
int  ukc_down_write_trylock(struct rw_semaphore *s);
int  ukc_down_write_killable(struct rw_semaphore *s);
void ukc_up_write(struct rw_semaphore *s);
void ukc_downgrade_write(struct rw_semaphore *s);
#define down_read(s)            ukc_down_read(s)
#define down_read_nested(s, c)  ukc_down_read(s)
#define down_read_trylock(s)    ukc_down_read_trylock(s)
#define down_read_killable(s)   ukc_down_read_killable(s)
#define up_read(s)              ukc_up_read(s)
#define down_write(s)           ukc_down_write(s)
#define down_write_nested(s, c) ukc_down_write(s)
#define down_write_trylock(s)   ukc_down_write_trylock(s)
#define down_write_killable(s)  ukc_down_write_killable(s)
#define up_write(s)             ukc_up_write(s)
#define downgrade_write(s)      ukc_downgrade_write(s)
static inline int rwsem_is_locked(struct rw_semaphore *s) { return READ_ONCE(s->count) != 0; }
static inline int rwsem_is_contended(struct rw_semaphore *s) { return READ_ONCE(s->waiters) != 0; }

/* ---- counting semaphore ------------------------------------------------------------------------------------------ */
struct semaphore {
    unsigned int count;
    unsigned int waiters;
};
#define __SEMAPHORE_INITIALIZER(name, n) { .count = (n), .waiters = 0 }
#define DEFINE_SEMAPHORE(name, n) struct semaphore name = __SEMAPHORE_INITIALIZER(name, n)
static inline void sema_init(struct semaphore *s, int val) { s->count = (unsigned int)val; s->waiters = 0; }
void ukc_down(struct semaphore *s);
int  ukc_down_interruptible(struct semaphore *s);
int  ukc_down_killable(struct semaphore *s);
int  ukc_down_trylock(struct semaphore *s);     /* 0 when acquired, 1 when not (Linux's inverted convention) */
int  ukc_down_timeout(struct semaphore *s, long jiffies_timeout);
void ukc_up(struct semaphore *s);
#define down(s)               ukc_down(s)
#define down_interruptible(s) ukc_down_interruptible(s)
#define down_killable(s)      ukc_down_killable(s)
#define down_trylock(s)       ukc_down_trylock(s)
#define down_timeout(s, t)    ukc_down_timeout(s, t)
#define up(s)                 ukc_up(s)

/* ---- wait queues ---------------------------------------------------------------------------------------------- */
struct wait_queue_entry;
typedef int (*wait_queue_func_t)(struct wait_queue_entry *wq_entry, unsigned int mode, int flags, void *key);
struct wait_queue_entry {
    unsigned int      flags;
    void             *private;
    wait_queue_func_t func;
    struct list_head  entry;
};
typedef struct wait_queue_entry wait_queue_entry_t;
#define WQ_FLAG_EXCLUSIVE 0x01
#define WQ_FLAG_WOKEN     0x02
struct wait_queue_head {
    spinlock_t       lock;
    struct list_head head;
};
typedef struct wait_queue_head wait_queue_head_t;
#define __WAIT_QUEUE_HEAD_INITIALIZER(name) { .lock = __SPIN_LOCK_UNLOCKED(name.lock), .head = { &(name).head, &(name).head } }
#define DECLARE_WAIT_QUEUE_HEAD(name) struct wait_queue_head name = __WAIT_QUEUE_HEAD_INITIALIZER(name)
static inline void __init_waitqueue_head(struct wait_queue_head *wq, const char *name, struct lock_class_key *k)
{ (void)name; (void)k; spin_lock_init(&wq->lock); INIT_LIST_HEAD(&wq->head); }
#define init_waitqueue_head(wq) __init_waitqueue_head((wq), #wq, NULL)
int autoremove_wake_function(struct wait_queue_entry *e, unsigned int mode, int sync, void *key);
int default_wake_function(struct wait_queue_entry *e, unsigned int mode, int sync, void *key);
void init_wait_entry(struct wait_queue_entry *e, int flags);
#define DEFINE_WAIT_FUNC(name, function) \
    struct wait_queue_entry name = { .private = current, .func = function, .entry = LIST_HEAD_INIT((name).entry) }
#define DEFINE_WAIT(name) DEFINE_WAIT_FUNC(name, autoremove_wake_function)
#define init_wait(e) init_wait_entry(e, 0)
void add_wait_queue(struct wait_queue_head *wq, struct wait_queue_entry *e);
void remove_wait_queue(struct wait_queue_head *wq, struct wait_queue_entry *e);
void prepare_to_wait(struct wait_queue_head *wq, struct wait_queue_entry *e, int state);
void prepare_to_wait_exclusive(struct wait_queue_head *wq, struct wait_queue_entry *e, int state);
long prepare_to_wait_event(struct wait_queue_head *wq, struct wait_queue_entry *e, int state);
void finish_wait(struct wait_queue_head *wq, struct wait_queue_entry *e);
void __wake_up(struct wait_queue_head *wq, unsigned int mode, int nr, void *key);
#define wake_up(wq)                   __wake_up(wq, TASK_NORMAL, 1, NULL)
#define wake_up_all(wq)               __wake_up(wq, TASK_NORMAL, 0, NULL)
#define wake_up_nr(wq, nr)            __wake_up(wq, TASK_NORMAL, nr, NULL)
#define wake_up_interruptible(wq)     __wake_up(wq, TASK_INTERRUPTIBLE, 1, NULL)
#define wake_up_interruptible_all(wq) __wake_up(wq, TASK_INTERRUPTIBLE, 0, NULL)
static inline int waitqueue_active(struct wait_queue_head *wq) { return !list_empty(&wq->head); }
static inline bool wq_has_sleeper(struct wait_queue_head *wq) { smp_mb(); return waitqueue_active(wq); }

/* wait_event family: Linux's loop (prepare_to_wait_event, check, schedule), so the same wake-up protocol holds. */
#define ___wait_event(wq, cond, state, exclusive, ret, cmd) ({                                         \
    __label__ __out;                                                                                   \
    long __ret = ret;                                                                                  \
    struct wait_queue_entry __wq_entry;                                                                \
    init_wait_entry(&__wq_entry, (exclusive) ? WQ_FLAG_EXCLUSIVE : 0);                                 \
    for (;;) {                                                                                         \
        long __int = prepare_to_wait_event(&(wq), &__wq_entry, state);                                 \
        if (cond) break;                                                                               \
        if (((state) & (TASK_INTERRUPTIBLE | TASK_WAKEKILL)) && __int) { __ret = __int; goto __out; } \
        cmd;                                                                                           \
    }                                                                                                  \
    finish_wait(&(wq), &__wq_entry);                                                                   \
__out: __ret;                                                                                          \
})
#define wait_event(wq, cond) do { if (cond) break; \
    (void)___wait_event(wq, cond, TASK_UNINTERRUPTIBLE, 0, 0, schedule()); } while (0)
#define wait_event_interruptible(wq, cond) ({ int __r = 0; if (!(cond)) \
    __r = (int)___wait_event(wq, cond, TASK_INTERRUPTIBLE, 0, 0, schedule()); __r; })
#define wait_event_killable(wq, cond) ({ int __r = 0; if (!(cond)) \
    __r = (int)___wait_event(wq, cond, TASK_KILLABLE, 0, 0, schedule()); __r; })
#define ___wait_cond_timeout(cond) ({ bool __c = (cond); if (__c && !__ret) __ret = 1; __c || !__ret; })
#define wait_event_timeout(wq, cond, timeout) ({ long __ret = (timeout); if (!___wait_cond_timeout(cond)) { \
    __ret = ___wait_event(wq, ___wait_cond_timeout(cond), TASK_UNINTERRUPTIBLE, 0, timeout, __ret = schedule_timeout(__ret)); } __ret; })
#define wait_event_interruptible_timeout(wq, cond, timeout) ({ long __ret = (timeout); if (!___wait_cond_timeout(cond)) { \
    __ret = ___wait_event(wq, ___wait_cond_timeout(cond), TASK_INTERRUPTIBLE, 0, timeout, __ret = schedule_timeout(__ret)); } __ret; })

/* ---- bit waits ------------------------------------------------------------------------------------------------ */
int ukc_wait_on_bit_lock(unsigned long *word, int bit, unsigned int mode);
void wake_up_bit(void *word, int bit);
static inline int wait_on_bit_lock(unsigned long *word, int bit, unsigned int mode)
{
    if (!test_and_set_bit(bit, word)) return 0;
    return ukc_wait_on_bit_lock(word, bit, mode);
}
int ukc_wait_on_bit(unsigned long *word, int bit, unsigned int mode);
static inline int wait_on_bit(unsigned long *word, int bit, unsigned int mode)
{
    if (!test_bit(bit, word)) return 0;
    return ukc_wait_on_bit(word, bit, mode);
}
static inline void clear_and_wake_up_bit(int bit, void *word)
{ clear_bit_unlock(bit, (unsigned long *)word); smp_mb__after_atomic(); wake_up_bit(word, bit); }

/* ---- completion ------------------------------------------------------------------------------------------------ */
struct completion {
    unsigned int done;      /* UINT_MAX after complete_all */
    unsigned int waiters;
};
#define COMPLETION_INITIALIZER(work) { .done = 0, .waiters = 0 }
#define DECLARE_COMPLETION(work) struct completion work = COMPLETION_INITIALIZER(work)
#define DECLARE_COMPLETION_ONSTACK(work) DECLARE_COMPLETION(work)
static inline void init_completion(struct completion *c) { c->done = 0; c->waiters = 0; }
static inline void reinit_completion(struct completion *c) { c->done = 0; }
void complete(struct completion *c);
void complete_all(struct completion *c);
void wait_for_completion(struct completion *c);
int  wait_for_completion_interruptible(struct completion *c);
int  wait_for_completion_killable(struct completion *c);
unsigned long wait_for_completion_timeout(struct completion *c, unsigned long timeout);
bool try_wait_for_completion(struct completion *c);
bool completion_done(struct completion *c);

/* ---- RCU: readers disable preemption (interrupts on XNU); synchronize_rcu waits until every CPU has run thread
 * context once (ukc_synchronize_rcu). nvidia-uvm only reaches it through Linux inlines. ------------------------ */
#define rcu_read_lock()          ukc_preempt_disable()
#define rcu_read_unlock()        ukc_preempt_enable()
#define rcu_dereference(p)       READ_ONCE(p)
#define rcu_dereference_raw(p)   READ_ONCE(p)
#define rcu_dereference_protected(p, c) (p)
#define rcu_assign_pointer(p, v) smp_store_release(&(p), (v))
#define RCU_INIT_POINTER(p, v)   WRITE_ONCE(p, v)
#define rcu_access_pointer(p)    READ_ONCE(p)
void ukc_synchronize_rcu(void);
#define synchronize_rcu() ukc_synchronize_rcu()

#endif
