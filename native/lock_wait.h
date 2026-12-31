/* Wait accounting for a process-wide mutex (audit PA5: measure before splitting vfd's and guest_fd's global locks).
 * An uncontended lock costs one trylock. A contended one is timed; at exit one stderr line gives the count, the
 * total and the longest wait, when some thread waited and the runtime's lines were asked for (nvg_stderr.h). */
#ifndef NVG_LOCK_WAIT_H
#define NVG_LOCK_WAIT_H
#include <pthread.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <time.h>
#include "nvg_stderr.h"

#define NVG_LOCK_HOLDERS 48
/* Also the holds of more than 1 ms, by the function that took the lock (who keeps the others waiting) */
struct nvg_lock_wait { const char *name; _Atomic uint64_t waits, total_ns, max_ns;
    const char *holder; uint64_t since;   /* written only by the thread holding the lock */
    struct { const char *fn; uint64_t n, total_ns, max_ns; } holds[NVG_LOCK_HOLDERS]; };

static inline uint64_t nvg_lock_wait_now(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000000000u + (uint64_t)t.tv_nsec;
}
static inline int nvg_lock_timed_at(pthread_mutex_t *m, struct nvg_lock_wait *w, const char *fn)
{
    if (!pthread_mutex_trylock(m)) { w->holder = fn; w->since = nvg_lock_wait_now(); return 0; }
    const uint64_t t0 = nvg_lock_wait_now();
    const int rc = pthread_mutex_lock(m);
    const uint64_t d = nvg_lock_wait_now() - t0;
    atomic_fetch_add_explicit(&w->waits, 1, memory_order_relaxed);
    atomic_fetch_add_explicit(&w->total_ns, d, memory_order_relaxed);
    uint64_t mx = atomic_load_explicit(&w->max_ns, memory_order_relaxed);
    while (d > mx && !atomic_compare_exchange_weak_explicit(&w->max_ns, &mx, d, memory_order_relaxed, memory_order_relaxed)) {}
    w->holder = fn; w->since = nvg_lock_wait_now();
    return rc;
}
#define nvg_lock_timed(m, w) nvg_lock_timed_at((m), (w), __func__)
/* Release; a hold over 1 ms is counted against the function that took the lock (holds[] is under the lock) */
static inline int nvg_lock_release(pthread_mutex_t *m, struct nvg_lock_wait *w)
{
    const char *fn = w->holder;
    const uint64_t d = w->since ? nvg_lock_wait_now() - w->since : 0;
    w->holder = NULL; w->since = 0;
    if (fn && d > 1000000u) {
        unsigned k = 0;
        while (k < NVG_LOCK_HOLDERS && w->holds[k].fn && w->holds[k].fn != fn) k++;
        if (k == NVG_LOCK_HOLDERS) k = NVG_LOCK_HOLDERS - 1;   /* the last slot takes the rest */
        if (!w->holds[k].fn) w->holds[k].fn = fn;
        w->holds[k].n++; w->holds[k].total_ns += d; if (d > w->holds[k].max_ns) w->holds[k].max_ns = d;
    }
    return pthread_mutex_unlock(m);
}
static inline void nvg_lock_wait_report(const struct nvg_lock_wait *w)
{
    const uint64_t n = nvg_stderr_on() ? atomic_load(&w->waits) : 0;
    if (n) fprintf(stderr, "NVG_LOCK_WAIT lock=%s waits=%llu total_us=%llu max_us=%llu\n", w->name, (unsigned long long)n,
                   (unsigned long long)(atomic_load(&w->total_ns) / 1000u), (unsigned long long)(atomic_load(&w->max_ns) / 1000u));
    for (unsigned k = 0; n && k < NVG_LOCK_HOLDERS && w->holds[k].fn; k++)
        fprintf(stderr, "NVG_LOCK_HOLD lock=%s fn=%s holds_over_1ms=%llu total_us=%llu max_us=%llu\n", w->name, w->holds[k].fn,
                (unsigned long long)w->holds[k].n, (unsigned long long)(w->holds[k].total_ns / 1000u), (unsigned long long)(w->holds[k].max_ns / 1000u));
}
#endif
