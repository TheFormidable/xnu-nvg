// SPDX-License-Identifier: Apache-2.0
// Host stand-in for the ukc_kpi_* functions ukc needs beyond nvxnu_kpi.h (src/ukc_internal.h), for the host tests.
// Test-only; the XNU side is tramo U2 (kernel/docs/K-UVM-nvgrm.md). Built with the host libc, unlike the ukc objects.
#define _GNU_SOURCE
#include <sched.h>
#include <stdio.h>
#include <stdlib.h>
#include "nvxnu_kpi.h"

struct ukc_preempt_slot { int depth; int saved_irq; };

int ukc_host_signal_pending;   /* what the test says the calling "process" has pending: 0, 1 (any), 2 (fatal) */

int ukc_kpi_signal_pending(int fatal_only)
{
    return fatal_only ? ukc_host_signal_pending == 2 : ukc_host_signal_pending != 0;
}

/* On XNU: an IPI to every CPU with interrupts off. On the host there is one thread per CPU at most to run it from, so
 * fn runs once per CPU on the calling thread, interrupts "off", which is what fn can observe. */
void ukc_kpi_on_each_cpu(void (*fn)(void *arg), void *arg)
{
    unsigned int i, n = nvxnu_kpi_cpu_count();
    for (i = 0; i < n; i++) {
        int prev = nvxnu_kpi_set_interrupts(0);
        fn(arg);
        nvxnu_kpi_set_interrupts(prev);
    }
}

void ukc_kpi_yield(void) { sched_yield(); }

static __thread struct ukc_preempt_slot t_slot;
struct ukc_preempt_slot *ukc_kpi_preempt_slot(void) { return &t_slot; }

/* the tests' failure report (test_ukc.c has no libc) */
void ukc_host_fail(const char *file, int line, const char *what)
{
    fprintf(stderr, "FAIL %s:%d: %s\n", file, line, what);
    abort();
}
void ukc_host_note(const char *text) { fputs(text, stdout); fflush(stdout); }
