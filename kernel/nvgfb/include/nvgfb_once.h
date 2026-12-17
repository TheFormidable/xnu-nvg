/* One thread call of a kind at a time, without losing a request (C-144).
 *
 * thread_call_enter on a call that is already running queues it again, and another thread of the group runs it while
 * the first is still inside (blocked on the work loop's gate, say). A source that fires faster than the call drains --
 * the cursor at the mouse's rate, flip and semaphore events at the display's -- then parks one more thread per event
 * until the group reaches its thread cap and the kernel panics. The vblank and the flip poll drop the event when one is
 * running (the next is a refresh away); the cursor, the flip done and the semaphore release must not be dropped, so
 * this coalesces them: a request while the call runs leaves one "again" mark, and the call, when it ends, schedules
 * itself once more. The call reads the latest state when it runs (position, event counter, pending bits), so one run
 * after the last request serves every request made while it was busy.
 *
 * Pure C with compiler atomics; tested on the host (host/test_once.c).
 */
#ifndef NVGFB_ONCE_H
#define NVGFB_ONCE_H

#include <stdint.h>

enum { NVGFB_ONCE_IDLE = 0u, NVGFB_ONCE_BUSY = 1u, NVGFB_ONCE_AGAIN = 2u };

/* A request. Nonzero: the caller schedules the call (it was idle); zero: one is already scheduled or running, and it
 * will run again after this request if it was running. */
static inline int nvgfb_once_arm(volatile uint32_t *s)
{
    uint32_t cur = __atomic_load_n(s, __ATOMIC_ACQUIRE);
    for (;;) {
        const uint32_t next = cur == NVGFB_ONCE_IDLE ? NVGFB_ONCE_BUSY : NVGFB_ONCE_AGAIN;
        if (cur == NVGFB_ONCE_AGAIN) return 0;
        if (__atomic_compare_exchange_n(s, &cur, next, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE))
            return cur == NVGFB_ONCE_IDLE;
    }
}

/* The call starts its work: requests from now on are served by a run after this one. */
static inline void nvgfb_once_begin(volatile uint32_t *s)
{
    uint32_t cur = NVGFB_ONCE_AGAIN;
    (void)__atomic_compare_exchange_n(s, &cur, NVGFB_ONCE_BUSY, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE);
}

/* The call has finished its work. Nonzero: a request came while it ran; the caller schedules it again (the state stays
 * busy, so no other request schedules a second one). Zero: idle again. */
static inline int nvgfb_once_end(volatile uint32_t *s)
{
    uint32_t cur = NVGFB_ONCE_BUSY;
    if (__atomic_compare_exchange_n(s, &cur, NVGFB_ONCE_IDLE, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE))
        return 0;
    __atomic_store_n(s, NVGFB_ONCE_BUSY, __ATOMIC_RELEASE);   /* was AGAIN */
    return 1;
}

#endif
