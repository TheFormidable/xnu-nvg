/* SPDX-License-Identifier: GPL-3.0-only
 *
 * Which of a display pipe's n transaction records a new transaction takes (nvga_present_pipe.cpp). A record the family
 * never collected (isTransactionComplete not asked) stays finished for ever: with all n such, every later transaction
 * would be answered NotReady and the screen would stop for good. */
#ifndef NVGA_PS_SLOT_H
#define NVGA_PS_SLOT_H
#include <stdint.h>

/* A free record; with none, the finished one taken longest ago (*stale = 1); n when every record is still in flight.
 * seq[i]: the order the records were taken in. */
static inline unsigned nvga_ps_slot(const uint32_t *state, const uint64_t *seq, unsigned n, uint32_t free_state,
                                    uint32_t done_state, int *stale)
{
    unsigned old = n;
    *stale = 0;
    for (unsigned i = 0; i < n; i++) {
        if (state[i] == free_state)
            return i;
        if (state[i] == done_state && (old == n || seq[i] < seq[old]))
            old = i;
    }
    *stale = old != n;
    return old;
}
#endif
