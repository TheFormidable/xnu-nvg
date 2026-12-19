/* Wait accounting for a process-wide mutex (audit PA5: measure before splitting vfd's and guest_fd's global locks).
 * An uncontended lock costs one trylock. A contended one is timed; at exit one stderr line gives the count, the
 * total and the longest wait, only when some thread waited. No switch: nothing is printed when nobody waits. */
#ifndef NVG_LOCK_WAIT_H
#define NVG_LOCK_WAIT_H
#include <pthread.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <time.h>

struct nvg_lock_wait { const char *name; _Atomic uint64_t waits, total_ns, max_ns; };

static inline uint64_t nvg_lock_wait_now(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000000000u + (uint64_t)t.tv_nsec;
}
static inline int nvg_lock_timed(pthread_mutex_t *m, struct nvg_lock_wait *w)
{
    if (!pthread_mutex_trylock(m)) return 0;
    const uint64_t t0 = nvg_lock_wait_now();
    const int rc = pthread_mutex_lock(m);
    const uint64_t d = nvg_lock_wait_now() - t0;
    atomic_fetch_add_explicit(&w->waits, 1, memory_order_relaxed);
    atomic_fetch_add_explicit(&w->total_ns, d, memory_order_relaxed);
    uint64_t mx = atomic_load_explicit(&w->max_ns, memory_order_relaxed);
    while (d > mx && !atomic_compare_exchange_weak_explicit(&w->max_ns, &mx, d, memory_order_relaxed, memory_order_relaxed)) {}
    return rc;
}
static inline void nvg_lock_wait_report(const struct nvg_lock_wait *w)
{
    const uint64_t n = atomic_load(&w->waits);
    if (n) fprintf(stderr, "NVG_LOCK_WAIT lock=%s waits=%llu total_us=%llu max_us=%llu\n", w->name, (unsigned long long)n,
                   (unsigned long long)(atomic_load(&w->total_ns) / 1000u), (unsigned long long)(atomic_load(&w->max_ns) / 1000u));
}
#endif
