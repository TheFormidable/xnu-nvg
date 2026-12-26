// SPDX-License-Identifier: GPL-3.0-only
// ukc: spinning locks, sleeping locks, wait queues, bit waits, completions, RCU grace periods (ukc/sync.h).
#include "ukc_internal.h"

/* ---- parking table ------------------------------------------------------------------------------------------ */
#define UKC_PARK_BUCKETS 128
static void *g_park[UKC_PARK_BUCKETS];

static unsigned int park_hash(const void *obj)
{
    unsigned long v = (unsigned long)obj;
    return (unsigned int)((v >> 4) * GOLDEN_RATIO_64 >> 57) & (UKC_PARK_BUCKETS - 1);
}

int ukc_park_init(void)
{
    unsigned int i;
    for (i = 0; i < UKC_PARK_BUCKETS; i++) {
        g_park[i] = nvxnu_kpi_spin_alloc();
        if (!g_park[i]) { ukc_park_exit(); return -ENOMEM; }
    }
    return 0;
}

void ukc_park_exit(void)
{
    unsigned int i;
    for (i = 0; i < UKC_PARK_BUCKETS; i++)
        if (g_park[i]) { nvxnu_kpi_spin_free(g_park[i]); g_park[i] = NULL; }
}

void *ukc_park_lock(const void *obj)
{
    void *l = g_park[park_hash(obj)];
    nvxnu_kpi_spin_lock(l);
    return l;
}

void ukc_park_unlock(void *bucket) { nvxnu_kpi_spin_unlock(bucket); }

int ukc_park_sleep(void *bucket, const void *event, int interruptible, u64 timeout_ns)
{
    if (timeout_ns)
        return nvxnu_kpi_spin_sleep_timeout(bucket, event, interruptible, timeout_ns);
    return nvxnu_kpi_spin_sleep(bucket, event, interruptible);
}

void ukc_park_wake(const void *event, int one) { nvxnu_kpi_wakeup(event, one); }

/* ---- spinlock_t / rwlock_t ------------------------------------------------------------------------------------- */
unsigned long ukc_spin_lock_irqsave(spinlock_t *l)
{
    int prev = nvxnu_kpi_set_interrupts(0);
    while (__atomic_exchange_n(&l->locked, 1, __ATOMIC_ACQUIRE))
        while (__atomic_load_n(&l->locked, __ATOMIC_RELAXED))
            cpu_relax();
    return (unsigned long)prev;
}

int ukc_spin_trylock_irqsave(spinlock_t *l, unsigned long *flags)
{
    int prev = nvxnu_kpi_set_interrupts(0);
    if (__atomic_exchange_n(&l->locked, 1, __ATOMIC_ACQUIRE)) {
        nvxnu_kpi_set_interrupts(prev);
        return 0;
    }
    *flags = (unsigned long)prev;
    return 1;
}

void ukc_spin_unlock_irqrestore(spinlock_t *l, unsigned long flags)
{
    WARN_ON_ONCE(!l->locked);
    __atomic_store_n(&l->locked, 0, __ATOMIC_RELEASE);
    nvxnu_kpi_set_interrupts((int)flags);
}

unsigned long ukc_read_lock_irqsave(rwlock_t *l)
{
    int prev = nvxnu_kpi_set_interrupts(0);
    for (;;) {
        int c = __atomic_load_n(&l->cnt, __ATOMIC_RELAXED);
        if (c >= 0 && __atomic_compare_exchange_n(&l->cnt, &c, c + 1, 0, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED))
            break;
        cpu_relax();
    }
    return (unsigned long)prev;
}

void ukc_read_unlock_irqrestore(rwlock_t *l, unsigned long f)
{
    WARN_ON_ONCE(__atomic_load_n(&l->cnt, __ATOMIC_RELAXED) <= 0);
    __atomic_fetch_sub(&l->cnt, 1, __ATOMIC_RELEASE);
    nvxnu_kpi_set_interrupts((int)f);
}

unsigned long ukc_write_lock_irqsave(rwlock_t *l)
{
    int prev = nvxnu_kpi_set_interrupts(0);
    for (;;) {
        int c = 0;
        if (__atomic_compare_exchange_n(&l->cnt, &c, -1, 0, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED))
            break;
        cpu_relax();
    }
    return (unsigned long)prev;
}

void ukc_write_unlock_irqrestore(rwlock_t *l, unsigned long f)
{
    WARN_ON_ONCE(__atomic_load_n(&l->cnt, __ATOMIC_RELAXED) != -1);
    __atomic_store_n(&l->cnt, 0, __ATOMIC_RELEASE);
    nvxnu_kpi_set_interrupts((int)f);
}

/* ---- mutex -------------------------------------------------------------------------------------------------- */
static int mutex_lock_common(struct mutex *m, int interruptible)
{
    struct task_struct *me = current;
    void *b;
    might_sleep();
    b = ukc_park_lock(m);
    while (m->owner) {
        int r;
        WARN_ON_ONCE(m->owner == me);        /* recursive lock: Linux deadlocks here too */
        m->waiters++;
        r = ukc_park_sleep(b, m, interruptible, 0);
        m->waiters--;
        if (r == 1 && interruptible) { ukc_park_unlock(b); return -EINTR; }
    }
    m->owner = me;
    ukc_park_unlock(b);
    return 0;
}
void ukc_mutex_lock(struct mutex *m) { (void)mutex_lock_common(m, 0); }
int  ukc_mutex_lock_interruptible(struct mutex *m) { return mutex_lock_common(m, 1); }

int ukc_mutex_trylock(struct mutex *m)
{
    struct task_struct *me = current;
    void *b = ukc_park_lock(m);
    int ok = m->owner == NULL;
    if (ok) m->owner = me;
    ukc_park_unlock(b);
    return ok;
}

void ukc_mutex_unlock(struct mutex *m)
{
    void *b = ukc_park_lock(m);
    WARN_ON_ONCE(m->owner == NULL);
    m->owner = NULL;
    if (m->waiters) ukc_park_wake(m, 1);
    ukc_park_unlock(b);
}

/* ---- rw_semaphore: writer-preferring ------------------------------------------------------------------------- */
static int rwsem_read_common(struct rw_semaphore *s, int interruptible)
{
    void *b;
    might_sleep();
    b = ukc_park_lock(s);
    while (s->count < 0 || s->writers_waiting) {
        int r;
        s->waiters++;
        r = ukc_park_sleep(b, s, interruptible, 0);
        s->waiters--;
        if (r == 1 && interruptible) { ukc_park_unlock(b); return -EINTR; }
    }
    s->count++;
    ukc_park_unlock(b);
    return 0;
}
void ukc_down_read(struct rw_semaphore *s) { (void)rwsem_read_common(s, 0); }
int  ukc_down_read_killable(struct rw_semaphore *s) { return rwsem_read_common(s, 1); }

int ukc_down_read_trylock(struct rw_semaphore *s)
{
    void *b = ukc_park_lock(s);
    int ok = s->count >= 0 && !s->writers_waiting;
    if (ok) s->count++;
    ukc_park_unlock(b);
    return ok;
}

void ukc_up_read(struct rw_semaphore *s)
{
    void *b = ukc_park_lock(s);
    WARN_ON_ONCE(s->count <= 0);
    if (--s->count == 0 && s->waiters) ukc_park_wake(s, 0);
    ukc_park_unlock(b);
}

static int rwsem_write_common(struct rw_semaphore *s, int interruptible)
{
    struct task_struct *me = current;
    void *b;
    might_sleep();
    b = ukc_park_lock(s);
    s->writers_waiting++;
    while (s->count != 0) {
        int r;
        s->waiters++;
        r = ukc_park_sleep(b, s, interruptible, 0);
        s->waiters--;
        if (r == 1 && interruptible) {
            /* readers held back for this writer may run again */
            if (--s->writers_waiting == 0 && s->waiters) ukc_park_wake(s, 0);
            ukc_park_unlock(b);
            return -EINTR;
        }
    }
    s->writers_waiting--;
    s->count = -1;
    s->owner = me;
    ukc_park_unlock(b);
    return 0;
}
void ukc_down_write(struct rw_semaphore *s) { (void)rwsem_write_common(s, 0); }
int  ukc_down_write_killable(struct rw_semaphore *s) { return rwsem_write_common(s, 1); }

int ukc_down_write_trylock(struct rw_semaphore *s)
{
    struct task_struct *me = current;
    void *b = ukc_park_lock(s);
    int ok = s->count == 0;
    if (ok) { s->count = -1; s->owner = me; }
    ukc_park_unlock(b);
    return ok;
}

void ukc_up_write(struct rw_semaphore *s)
{
    void *b = ukc_park_lock(s);
    WARN_ON_ONCE(s->count != -1);
    s->count = 0;
    s->owner = NULL;
    if (s->waiters) ukc_park_wake(s, 0);
    ukc_park_unlock(b);
}

void ukc_downgrade_write(struct rw_semaphore *s)
{
    void *b = ukc_park_lock(s);
    WARN_ON_ONCE(s->count != -1);
    s->count = 1;
    s->owner = NULL;
    if (s->waiters) ukc_park_wake(s, 0);
    ukc_park_unlock(b);
}

/* ---- semaphore ----------------------------------------------------------------------------------------------- */
static int down_common(struct semaphore *s, int interruptible, u64 timeout_ns)
{
    void *b;
    u64 deadline = timeout_ns ? ukc_ktime_ns() + timeout_ns : 0;
    might_sleep();
    b = ukc_park_lock(s);
    while (s->count == 0) {
        int r;
        u64 left = 0;
        if (deadline) {
            u64 now = ukc_ktime_ns();
            if (now >= deadline) { ukc_park_unlock(b); return -ETIME; }
            left = deadline - now;
        }
        s->waiters++;
        r = ukc_park_sleep(b, s, interruptible, left);
        s->waiters--;
        if (r == 1 && interruptible) { ukc_park_unlock(b); return -EINTR; }
    }
    s->count--;
    ukc_park_unlock(b);
    return 0;
}
void ukc_down(struct semaphore *s) { (void)down_common(s, 0, 0); }
int  ukc_down_interruptible(struct semaphore *s) { return down_common(s, 1, 0); }
int  ukc_down_killable(struct semaphore *s) { return down_common(s, 1, 0); }
int  ukc_down_timeout(struct semaphore *s, long j) { return down_common(s, 0, jiffies_to_nsecs(j > 0 ? j : 1)); }

int ukc_down_trylock(struct semaphore *s)
{
    void *b = ukc_park_lock(s);
    int got = s->count > 0;
    if (got) s->count--;
    ukc_park_unlock(b);
    return !got;
}

void ukc_up(struct semaphore *s)
{
    void *b = ukc_park_lock(s);
    s->count++;
    if (s->waiters) ukc_park_wake(s, 1);
    ukc_park_unlock(b);
}

/* ---- completion ---------------------------------------------------------------------------------------------- */
void complete(struct completion *c)
{
    void *b = ukc_park_lock(c);
    if (c->done != UINT_MAX) c->done++;
    if (c->waiters) ukc_park_wake(c, 0);
    ukc_park_unlock(b);
}

void complete_all(struct completion *c)
{
    void *b = ukc_park_lock(c);
    c->done = UINT_MAX;
    if (c->waiters) ukc_park_wake(c, 0);
    ukc_park_unlock(b);
}

static long wait_completion_common(struct completion *c, int interruptible, u64 timeout_ns)
{
    void *b;
    u64 deadline = timeout_ns ? ukc_ktime_ns() + timeout_ns : 0;
    might_sleep();
    b = ukc_park_lock(c);
    while (c->done == 0) {
        int r;
        u64 left = 0;
        if (deadline) {
            u64 now = ukc_ktime_ns();
            if (now >= deadline) { ukc_park_unlock(b); return 0; }
            left = deadline - now;
        }
        c->waiters++;
        r = ukc_park_sleep(b, c, interruptible, left);
        c->waiters--;
        if (r == 1 && interruptible) { ukc_park_unlock(b); return -ERESTARTSYS; }
    }
    if (c->done != UINT_MAX) c->done--;
    ukc_park_unlock(b);
    if (deadline) {
        u64 now = ukc_ktime_ns();
        return now >= deadline ? 1 : (long)max(nsecs_to_jiffies(deadline - now), 1UL);
    }
    return 1;
}
void wait_for_completion(struct completion *c) { (void)wait_completion_common(c, 0, 0); }
int  wait_for_completion_interruptible(struct completion *c) { long r = wait_completion_common(c, 1, 0); return r < 0 ? (int)r : 0; }
int  wait_for_completion_killable(struct completion *c) { long r = wait_completion_common(c, 1, 0); return r < 0 ? (int)r : 0; }
unsigned long wait_for_completion_timeout(struct completion *c, unsigned long t)
{
    long r = wait_completion_common(c, 0, jiffies_to_nsecs(t ? t : 1));
    return r > 0 ? (unsigned long)r : 0;
}

bool try_wait_for_completion(struct completion *c)
{
    void *b = ukc_park_lock(c);
    bool ok = c->done != 0;
    if (ok && c->done != UINT_MAX) c->done--;
    ukc_park_unlock(b);
    return ok;
}

bool completion_done(struct completion *c)
{
    void *b = ukc_park_lock(c);
    bool d = c->done != 0;
    ukc_park_unlock(b);
    return d;
}

/* ---- wait queues (Linux's protocol over schedule/wake_up_state) ----------------------------------------------- */
int default_wake_function(struct wait_queue_entry *e, unsigned int mode, int sync, void *key)
{
    (void)sync; (void)key;
    return wake_up_state((struct task_struct *)e->private, mode);
}

int autoremove_wake_function(struct wait_queue_entry *e, unsigned int mode, int sync, void *key)
{
    int r = default_wake_function(e, mode, sync, key);
    if (r) list_del_init(&e->entry);
    return r;
}

void init_wait_entry(struct wait_queue_entry *e, int flags)
{
    e->flags = (unsigned int)flags;
    e->private = current;
    e->func = autoremove_wake_function;
    INIT_LIST_HEAD(&e->entry);
}

void add_wait_queue(struct wait_queue_head *wq, struct wait_queue_entry *e)
{
    unsigned long f;
    e->flags &= ~WQ_FLAG_EXCLUSIVE;
    spin_lock_irqsave(&wq->lock, f);
    list_add(&e->entry, &wq->head);
    spin_unlock_irqrestore(&wq->lock, f);
}

void remove_wait_queue(struct wait_queue_head *wq, struct wait_queue_entry *e)
{
    unsigned long f;
    spin_lock_irqsave(&wq->lock, f);
    list_del(&e->entry);
    spin_unlock_irqrestore(&wq->lock, f);
}

static void prepare_common(struct wait_queue_head *wq, struct wait_queue_entry *e, int state, int exclusive)
{
    unsigned long f;
    spin_lock_irqsave(&wq->lock, f);
    if (list_empty(&e->entry)) {
        if (exclusive) { e->flags |= WQ_FLAG_EXCLUSIVE; list_add_tail(&e->entry, &wq->head); }
        else list_add(&e->entry, &wq->head);
    }
    set_current_state(state);
    spin_unlock_irqrestore(&wq->lock, f);
}
void prepare_to_wait(struct wait_queue_head *wq, struct wait_queue_entry *e, int state) { e->flags &= ~WQ_FLAG_EXCLUSIVE; prepare_common(wq, e, state, 0); }
void prepare_to_wait_exclusive(struct wait_queue_head *wq, struct wait_queue_entry *e, int state) { prepare_common(wq, e, state, 1); }

long prepare_to_wait_event(struct wait_queue_head *wq, struct wait_queue_entry *e, int state)
{
    unsigned long f;
    long ret = 0;
    spin_lock_irqsave(&wq->lock, f);
    if (signal_pending_state((unsigned int)state, current)) {
        list_del_init(&e->entry);
        ret = -ERESTARTSYS;
    } else {
        if (list_empty(&e->entry)) {
            if (e->flags & WQ_FLAG_EXCLUSIVE) list_add_tail(&e->entry, &wq->head);
            else list_add(&e->entry, &wq->head);
        }
        set_current_state(state);
    }
    spin_unlock_irqrestore(&wq->lock, f);
    return ret;
}

void finish_wait(struct wait_queue_head *wq, struct wait_queue_entry *e)
{
    unsigned long f;
    __set_current_state(TASK_RUNNING);
    if (!list_empty_careful(&e->entry)) {
        spin_lock_irqsave(&wq->lock, f);
        list_del_init(&e->entry);
        spin_unlock_irqrestore(&wq->lock, f);
    }
}

void __wake_up(struct wait_queue_head *wq, unsigned int mode, int nr, void *key)
{
    struct wait_queue_entry *e, *n;
    unsigned long f;
    spin_lock_irqsave(&wq->lock, f);
    list_for_each_entry_safe(e, n, &wq->head, entry) {
        unsigned int flags = e->flags;
        int r = e->func(e, mode, 0, key);
        if (r < 0) break;
        if (r && (flags & WQ_FLAG_EXCLUSIVE) && nr > 0 && --nr == 0) break;
    }
    spin_unlock_irqrestore(&wq->lock, f);
}

/* ---- bit waits ---------------------------------------------------------------------------------------------- */
int ukc_wait_on_bit_lock(unsigned long *word, int bit, unsigned int mode)
{
    int interruptible = (mode & TASK_INTERRUPTIBLE) != 0;
    void *b;
    might_sleep();
    b = ukc_park_lock(word);
    while (test_and_set_bit(bit, word)) {
        if (ukc_park_sleep(b, word, interruptible, 0) == 1 && interruptible) { ukc_park_unlock(b); return -EINTR; }
    }
    ukc_park_unlock(b);
    return 0;
}

int ukc_wait_on_bit(unsigned long *word, int bit, unsigned int mode)
{
    int interruptible = (mode & TASK_INTERRUPTIBLE) != 0;
    void *b;
    might_sleep();
    b = ukc_park_lock(word);
    while (test_bit(bit, word)) {
        if (ukc_park_sleep(b, word, interruptible, 0) == 1 && interruptible) { ukc_park_unlock(b); return -EINTR; }
    }
    ukc_park_unlock(b);
    return 0;
}

void wake_up_bit(void *word, int bit)
{
    void *b = ukc_park_lock(word);
    (void)bit;
    ukc_park_wake(word, 0);
    ukc_park_unlock(b);
}

/* ---- RCU: readers run with interrupts off, so a rendezvous on every CPU is a grace period ---------------------- */
static void rcu_noop(void *arg) { (void)arg; }
void ukc_synchronize_rcu(void)
{
    might_sleep();
    ukc_kpi_on_each_cpu(rcu_noop, NULL);
}
