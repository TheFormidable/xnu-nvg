/* SPDX-License-Identifier: GPL-3.0-only */
/* Live switches: a comparison switch that can be flipped in a running process (WindowServer included) without logging
 * out. On when the environment says NAME=0 at start, or while the file /Users/Shared/xnu-nvg/live/NAME=0 exists
 * (no sudo: touch to turn it on, rm to turn it off). The file is looked at once a second at most. */
#ifndef NVG_LIVE_H
#define NVG_LIVE_H
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <time.h>

struct nvg_live { _Atomic int env; _Atomic int on; _Atomic int64_t next; };   /* zero-initialised: env unread */

static inline int nvg_live_off(struct nvg_live *l, const char *name)
{
    int e = atomic_load_explicit(&l->env, memory_order_relaxed);
    if (!e) { const char *v = getenv(name); e = v && v[0] == '0' ? 2 : 1; atomic_store_explicit(&l->env, e, memory_order_relaxed); }
    if (e == 2) return 1;
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    const int64_t now = (int64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
    int64_t nx = atomic_load_explicit(&l->next, memory_order_relaxed);
    if (now >= nx && atomic_compare_exchange_strong(&l->next, &nx, now + 1000)) {
        char p[160]; struct stat st;
        snprintf(p, sizeof p, "/Users/Shared/xnu-nvg/live/%s=0", name);
        atomic_store_explicit(&l->on, stat(p, &st) == 0, memory_order_relaxed);
    }
    return atomic_load_explicit(&l->on, memory_order_relaxed);
}
#endif
