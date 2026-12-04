/*
 * XNU layer for NVIDIA's RM (K0e): spin locks, mutexes, semaphores, reader/writer locks and wait queues.
 *
 * The return codes and context rules are Linux's (K0b §1, D-K14):
 *  - os_acquire_spinlock disables interrupts and returns the previous interrupt flag (EFLAGS.IF), which
 *    os_release_spinlock restores from the lock itself, as Linux does;
 *  - blocking acquires return NV_ERR_INVALID_REQUEST without blocking when the caller may not sleep;
 *  - conditional acquires return NV_ERR_TIMEOUT_RETRY when the lock is busy; os_cond_acquire_mutex also refuses
 *    with NV_ERR_INVALID_REQUEST when the caller may not sleep (Linux does), the semaphore and rwlock ones do not;
 *  - semaphores are counters, and a mutex is a semaphore of 1, as on Linux (NV_INIT_MUTEX);
 *  - a wait queue is a completion released with complete_all: a wake-up before the wait is not lost (K0b §3).
 *
 * Semaphores and wait queues guard their state with a kpi spin lock without disabling interrupts: nothing here
 * runs in primary interrupt context (D-K13), and a thread may only sleep with interrupts enabled.
 */
#include "os-interface.h"
#include "nvxnu_internal.h"

#define NVXNU_EFLAGS_IF 0x200ull

typedef struct { void *lock; int saved; } nvxnu_spinlock;
typedef struct { void *lock; NvS32 count; } nvxnu_sema;        /* lock: kpi spin lock */
struct os_wait_queue { void *lock; NvU32 done; };
typedef struct { void *rw; } nvxnu_rwlock;

/* --- spin locks ------------------------------------------------------------------------------------------ */

NV_STATUS NV_API_CALL os_alloc_spinlock(void **ppSpinlock)
{
    nvxnu_spinlock *s;
    NV_STATUS st = os_alloc_mem(ppSpinlock, sizeof(*s));

    if (st != NV_OK) {
        nv_printf(NV_DBG_ERRORS, "NVRM: failed to allocate spinlock!\n");
        return st;
    }
    s = *ppSpinlock;
    s->lock = nvxnu_kpi_spin_alloc();
    s->saved = 0;
    if (s->lock == NULL) {
        os_free_mem(s);
        *ppSpinlock = NULL;
        return NV_ERR_NO_MEMORY;
    }
    return NV_OK;
}

void NV_API_CALL os_free_spinlock(void *pSpinlock)
{
    nvxnu_spinlock *s = pSpinlock;

    if (s == NULL)
        return;
    nvxnu_kpi_spin_free(s->lock);
    os_free_mem(s);
}

NvU64 NV_API_CALL os_acquire_spinlock(void *pSpinlock)
{
    nvxnu_spinlock *s = pSpinlock;
    int prev = nvxnu_kpi_set_interrupts(0);

    nvxnu_kpi_spin_lock(s->lock);
    s->saved = prev;
    return prev ? NVXNU_EFLAGS_IF : 0;
}

void NV_API_CALL os_release_spinlock(void *pSpinlock, NvU64 oldIrql)
{
    nvxnu_spinlock *s = pSpinlock;
    int prev = s->saved;

    (void)oldIrql; /* Linux restores the state saved in the lock, not the argument */
    s->saved = 0;
    nvxnu_kpi_spin_unlock(s->lock);
    nvxnu_kpi_set_interrupts(prev);
}

/* --- semaphores and mutexes ------------------------------------------------------------------------------- */

static nvxnu_sema *sema_new(NvS32 initial)
{
    nvxnu_sema *s;

    if (os_alloc_mem((void **)&s, sizeof(*s)) != NV_OK)
        return NULL;
    s->lock = nvxnu_kpi_spin_alloc();
    if (s->lock == NULL) {
        os_free_mem(s);
        return NULL;
    }
    s->count = initial;
    return s;
}

static void sema_delete(nvxnu_sema *s)
{
    if (s == NULL)
        return;
    nvxnu_kpi_spin_free(s->lock);
    os_free_mem(s);
}

static void sema_down(nvxnu_sema *s)
{
    nvxnu_kpi_spin_lock(s->lock);
    while (s->count <= 0)
        nvxnu_kpi_spin_sleep(s->lock, &s->count, 0);
    s->count--;
    nvxnu_kpi_spin_unlock(s->lock);
}

static int sema_trydown(nvxnu_sema *s)
{
    int taken = 0;
    nvxnu_kpi_spin_lock(s->lock);
    if (s->count > 0) {
        s->count--;
        taken = 1;
    }
    nvxnu_kpi_spin_unlock(s->lock);
    return taken;
}

static void sema_up(nvxnu_sema *s)
{
    nvxnu_kpi_spin_lock(s->lock);
    s->count++;
    nvxnu_kpi_spin_unlock(s->lock);
    nvxnu_kpi_wakeup(&s->count, 1);
}

NV_STATUS NV_API_CALL os_alloc_mutex(void **ppMutex)
{
    *ppMutex = sema_new(1);
    if (*ppMutex == NULL) {
        nv_printf(NV_DBG_ERRORS, "NVRM: failed to allocate mutex!\n");
        return NV_ERR_NO_MEMORY;
    }
    return NV_OK;
}

void NV_API_CALL os_free_mutex(void *pMutex)
{
    sema_delete(pMutex);
}

NV_STATUS NV_API_CALL os_acquire_mutex(void *pMutex)
{
    if (!nvxnu_may_sleep())
        return NV_ERR_INVALID_REQUEST;
    sema_down(pMutex);
    return NV_OK;
}

NV_STATUS NV_API_CALL os_cond_acquire_mutex(void *pMutex)
{
    if (!nvxnu_may_sleep())
        return NV_ERR_INVALID_REQUEST;
    return sema_trydown(pMutex) ? NV_OK : NV_ERR_TIMEOUT_RETRY;
}

void NV_API_CALL os_release_mutex(void *pMutex)
{
    sema_up(pMutex);
}

void *NV_API_CALL os_alloc_semaphore(NvU32 initialValue)
{
    void *s = sema_new((NvS32)initialValue);

    if (s == NULL)
        nv_printf(NV_DBG_ERRORS, "NVRM: failed to allocate semaphore!\n");
    return s;
}

void NV_API_CALL os_free_semaphore(void *pSema)
{
    sema_delete(pSema);
}

NV_STATUS NV_API_CALL os_acquire_semaphore(void *pSema)
{
    if (!nvxnu_may_sleep())
        return NV_ERR_INVALID_REQUEST;
    sema_down(pSema);
    return NV_OK;
}

NV_STATUS NV_API_CALL os_cond_acquire_semaphore(void *pSema)
{
    return sema_trydown(pSema) ? NV_OK : NV_ERR_TIMEOUT_RETRY;
}

NV_STATUS NV_API_CALL os_release_semaphore(void *pSema)
{
    sema_up(pSema);
    return NV_OK;
}

NvBool NV_API_CALL os_semaphore_may_sleep(void)
{
    return nvxnu_may_sleep() ? NV_TRUE : NV_FALSE;
}

/* --- reader/writer locks ---------------------------------------------------------------------------------- */

void *NV_API_CALL os_alloc_rwlock(void)
{
    nvxnu_rwlock *l;

    if (os_alloc_mem((void **)&l, sizeof(*l)) != NV_OK) {
        nv_printf(NV_DBG_ERRORS, "NVRM: failed to allocate a struct os_rwlock_t!\n");
        return NULL;
    }
    l->rw = nvxnu_kpi_rw_alloc();
    if (l->rw == NULL) {
        os_free_mem(l);
        return NULL;
    }
    return l;
}

void NV_API_CALL os_free_rwlock(void *pRwLock)
{
    nvxnu_rwlock *l = pRwLock;

    if (l == NULL)
        return;
    nvxnu_kpi_rw_free(l->rw);
    os_free_mem(l);
}

NV_STATUS NV_API_CALL os_acquire_rwlock_read(void *pRwLock)
{
    if (!nvxnu_may_sleep())
        return NV_ERR_INVALID_REQUEST;
    nvxnu_kpi_rw_lock_shared(((nvxnu_rwlock *)pRwLock)->rw);
    return NV_OK;
}

NV_STATUS NV_API_CALL os_acquire_rwlock_write(void *pRwLock)
{
    if (!nvxnu_may_sleep())
        return NV_ERR_INVALID_REQUEST;
    nvxnu_kpi_rw_lock_exclusive(((nvxnu_rwlock *)pRwLock)->rw);
    return NV_OK;
}

NV_STATUS NV_API_CALL os_cond_acquire_rwlock_read(void *pRwLock)
{
    return nvxnu_kpi_rw_try_shared(((nvxnu_rwlock *)pRwLock)->rw) ? NV_OK : NV_ERR_TIMEOUT_RETRY;
}

NV_STATUS NV_API_CALL os_cond_acquire_rwlock_write(void *pRwLock)
{
    return nvxnu_kpi_rw_try_exclusive(((nvxnu_rwlock *)pRwLock)->rw) ? NV_OK : NV_ERR_TIMEOUT_RETRY;
}

void NV_API_CALL os_release_rwlock_read(void *pRwLock)
{
    nvxnu_kpi_rw_unlock_shared(((nvxnu_rwlock *)pRwLock)->rw);
}

void NV_API_CALL os_release_rwlock_write(void *pRwLock)
{
    nvxnu_kpi_rw_unlock_exclusive(((nvxnu_rwlock *)pRwLock)->rw);
}

/* --- wait queues (completions) ---------------------------------------------------------------------------- */

NV_STATUS NV_API_CALL os_alloc_wait_queue(os_wait_queue **wq)
{
    os_wait_queue *q;

    if (os_alloc_mem((void **)&q, sizeof(*q)) != NV_OK) {
        *wq = NULL;
        return NV_ERR_NO_MEMORY;
    }
    q->lock = nvxnu_kpi_spin_alloc();
    if (q->lock == NULL) {
        os_free_mem(q);
        *wq = NULL;
        return NV_ERR_NO_MEMORY;
    }
    q->done = 0;
    *wq = q;
    return NV_OK;
}

void NV_API_CALL os_free_wait_queue(os_wait_queue *wq)
{
    if (wq == NULL)
        return;
    nvxnu_kpi_spin_free(wq->lock);
    os_free_mem(wq);
}

static void wait_done(os_wait_queue *wq, int interruptible)
{
    nvxnu_kpi_spin_lock(wq->lock);
    while (!wq->done) {
        if (nvxnu_kpi_spin_sleep(wq->lock, &wq->done, interruptible) != 0)
            break; /* interrupted: return without the event, as wait_for_completion_interruptible */
    }
    nvxnu_kpi_spin_unlock(wq->lock);
}

void NV_API_CALL os_wait_uninterruptible(os_wait_queue *wq)
{
    wait_done(wq, 0);
}

void NV_API_CALL os_wait_interruptible(os_wait_queue *wq)
{
    wait_done(wq, 1);
}

void NV_API_CALL os_wake_up(os_wait_queue *wq)
{
    nvxnu_kpi_spin_lock(wq->lock);
    wq->done = 1; /* complete_all: every present and future wait returns */
    nvxnu_kpi_spin_unlock(wq->lock);
    nvxnu_kpi_wakeup(&wq->done, 0);
}
