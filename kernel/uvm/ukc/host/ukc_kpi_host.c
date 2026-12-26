// SPDX-License-Identifier: GPL-3.0-only
// Host stand-in for the ukc_kpi_* functions ukc needs beyond nvxnu_kpi.h (src/ukc_internal.h), for the host tests.
// Test-only; the XNU side is tramo U2 (kernel/docs/K-UVM-nvgrm.md). Built with the host libc, unlike the ukc objects.
#define _GNU_SOURCE
#include <sched.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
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

/* boot-args as the test sets them; same rules as XNU's PE_parse_boot_arg_str: words split by spaces, a bare name is
 * "1", the value is cut to size - 1 bytes. */
const char *ukc_host_boot_args = "";

int ukc_kpi_boot_arg(const char *name, char *buf, unsigned int size)
{
    const char *p = ukc_host_boot_args;
    size_t n = strlen(name);

    while (*p != '\0') {
        const char *w = p, *e;
        while (*p != '\0' && *p != ' ')
            p++;
        e = p;
        while (*p == ' ')
            p++;
        if ((size_t)(e - w) < n || strncmp(w, name, n) != 0)
            continue;
        if (w + n == e) {
            snprintf(buf, size, "1");
            return 1;
        }
        if (w[n] == '=') {
            snprintf(buf, size, "%.*s", (int)(e - w - n - 1), w + n + 1);
            return 1;
        }
    }
    return 0;
}

/* the tests' failure report (test_ukc.c has no libc) */
void ukc_host_fail(const char *file, int line, const char *what)
{
    fprintf(stderr, "FAIL %s:%d: %s\n", file, line, what);
    abort();
}
void ukc_host_note(const char *text) { fputs(text, stdout); fflush(stdout); }
