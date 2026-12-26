/* SPDX-License-Identifier: GPL-3.0-only */
/*
 * NVGAccelerator page-off ordering.
 *
 * A CPU page-off may release the family lock while waiting for GPU writers. Other page-offs can finish in that window.
 * Each copy receives a ticket before reading VRAM; successful copies publish their ticket when they finish. Comparing
 * the completed ticket with snapshots taken at unlock and at wait completion tells the caller whether a copy is still
 * needed, without trusting a validity bit that another thread may have changed during the wait.
 */
#ifndef NVGA_COPY_TIMELINE_H
#define NVGA_COPY_TIMELINE_H

typedef struct nvga_copy_timeline {
    unsigned long long issued;
    unsigned long long completed;
} nvga_copy_timeline;

static inline unsigned long long nvga_copy_ticket_issue(nvga_copy_timeline *timeline)
{
    return __atomic_add_fetch(&timeline->issued, 1ull, __ATOMIC_RELEASE);
}

static inline void nvga_copy_ticket_complete(nvga_copy_timeline *timeline, unsigned long long ticket)
{
    unsigned long long seen = __atomic_load_n(&timeline->completed, __ATOMIC_RELAXED);
    while (ticket > seen &&
           !__atomic_compare_exchange_n(&timeline->completed, &seen, ticket, 0, __ATOMIC_RELEASE, __ATOMIC_RELAXED))
        ;
}

static inline unsigned long long nvga_copy_timeline_snapshot(const nvga_copy_timeline *timeline)
{
    return __atomic_load_n(&timeline->issued, __ATOMIC_ACQUIRE);
}

static inline int nvga_copy_completed_after(const nvga_copy_timeline *timeline, unsigned long long snapshot)
{
    return __atomic_load_n(&timeline->completed, __ATOMIC_ACQUIRE) > snapshot;
}

/* Return true only when the current system-memory-valid bit is backed by a copy that makes this page-off redundant,
 * or when the family set that bit while no NVG copy ran. A copy that completed before waitEnd may have sampled VRAM
 * before the GPU writer finished, so the caller must copy again in that case. */
static inline int nvga_pageoff_copy_is_redundant(const nvga_copy_timeline *timeline, int validBefore,
                                                  int validNow, unsigned long long unlockSnapshot,
                                                  unsigned long long waitEndSnapshot)
{
    if (!validNow)
        return 0;
    if (nvga_copy_completed_after(timeline, waitEndSnapshot))
        return 1;
    if (nvga_copy_completed_after(timeline, unlockSnapshot))
        return 0;
    return !validBefore;
}

#endif
