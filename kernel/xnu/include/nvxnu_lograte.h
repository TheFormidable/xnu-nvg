/* SPDX-License-Identifier: GPL-3.0-only */
/* Kernel log pacing and Xid counting for NVGRM's printing (src/nvxnu_log.c). Pure, so host/test_lograte.c proves it.
 *
 * A storm of RM lines (a channel that faults every frame, a debug level raised by the registry) used to go to IOLog
 * whole and could fill the kernel log and slow every CPU that printed (audit 15-dic R4). Here at most
 * NVXNU_LOG_PER_S lines a second reach IOLog; the rest are counted and said in one line when printing resumes. The
 * layer's own ring (xnvg-log) still keeps every line. Xid lines are never dropped, and each one is counted with its
 * number (audit R3): the GPU service publishes the totals as xnvg-xid. */
#ifndef NVXNU_LOGRATE_H
#define NVXNU_LOGRATE_H

#define NVXNU_LOG_PER_S 200u

struct nvxnu_lograte {
    unsigned long long window_ns;   /* start of the current one-second window */
    unsigned int in_window;         /* lines printed in it */
    unsigned int dropped;           /* lines not printed since the last notice */
    unsigned long long dropped_total;
    unsigned long long xid_total;
    unsigned int xid_last;          /* the last Xid's number (0: none yet) */
    unsigned long long xid_last_ns;
};

/* The Xid number of an RM line "NVRM: Xid (PCI:0000:01:00): 69, pid=..., ..." or -1. */
static inline int nvxnu_xid_of(const char *t)
{
    const char *p = t;
    for (; p && *p; p++) {
        if (p[0] == 'X' && p[1] == 'i' && p[2] == 'd' && p[3] == ' ' && p[4] == '(') break;
    }
    if (!p || !*p) return -1;
    for (p += 5; *p && *p != ')'; p++) {}
    if (*p != ')' || p[1] != ':') return -1;
    p += 2;
    while (*p == ' ') p++;
    if (*p < '0' || *p > '9') return -1;
    int n = 0;
    while (*p >= '0' && *p <= '9' && n < 100000) n = n * 10 + (*p++ - '0');
    return n;
}

/* 1: print the line; 0: drop it (counted). *notice: lines dropped before this one, to say first (0: nothing). */
static inline int nvxnu_lograte_admit(struct nvxnu_lograte *r, const char *text, unsigned long long now_ns,
                                      unsigned int *notice)
{
    *notice = 0;
    int xid = nvxnu_xid_of(text);
    if (xid >= 0) { r->xid_total++; r->xid_last = (unsigned int)xid; r->xid_last_ns = now_ns; }
    if (now_ns - r->window_ns >= 1000000000ull || now_ns < r->window_ns) { r->window_ns = now_ns; r->in_window = 0; }
    if (xid < 0 && r->in_window >= NVXNU_LOG_PER_S) { r->dropped++; r->dropped_total++; return 0; }
    r->in_window++;
    *notice = r->dropped;
    r->dropped = 0;
    return 1;
}
#endif
