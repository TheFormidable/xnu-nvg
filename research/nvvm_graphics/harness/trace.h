/* Memory-access tracer for reverse engineering request structures passed to the
 * unmodified NVIDIA compiler libraries on a Linux CPU. Regions are kept PROT_NONE;
 * each access faults, is logged (offset, rip, read/write), the page is opened for
 * exactly one instruction (trap flag) and closed again. No library code is altered. */
#pragma once
#define _GNU_SOURCE
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <ucontext.h>
#include <unistd.h>
#include <setjmp.h>

#define TR_MAX_REGIONS 16
#define TR_MAX_LOG 200000

typedef struct { const char *name; uint8_t *base; size_t size; } tr_region;
typedef struct { uint16_t region; uint8_t write; uint32_t off; uint64_t rip; } tr_ev;

static tr_region tr_regions[TR_MAX_REGIONS];
static int tr_nregions;
static tr_ev *tr_log;
static size_t tr_nlog;
static int tr_pending = -1;
static int tr_enabled;
static volatile uint64_t tr_crash_rip, tr_crash_addr;
static sigjmp_buf *tr_jmp;
#include <setjmp.h>

static void *tr_alloc(const char *name, size_t size) {
    size = (size + 4095) & ~(size_t)4095;
    uint8_t *p = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (p == MAP_FAILED) { perror("mmap"); exit(1); }
    tr_regions[tr_nregions++] = (tr_region){ name, p, size };
    return p;
}
static void tr_arm(void) {
    for (int i = 0; i < tr_nregions; i++) mprotect(tr_regions[i].base, tr_regions[i].size, PROT_NONE);
    tr_enabled = 1;
}
static void tr_disarm(void) {
    tr_enabled = 0;
    for (int i = 0; i < tr_nregions; i++) mprotect(tr_regions[i].base, tr_regions[i].size, PROT_READ | PROT_WRITE);
}
static void tr_segv(int sig, siginfo_t *si, void *uc_) {
    ucontext_t *uc = uc_;
    uint8_t *a = si->si_addr;
    for (int i = 0; i < tr_nregions; i++) {
        tr_region *r = &tr_regions[i];
        if (a >= r->base && a < r->base + r->size && tr_enabled) {
            if (tr_nlog < TR_MAX_LOG)
                tr_log[tr_nlog++] = (tr_ev){ (uint16_t)i, (uint8_t)((uc->uc_mcontext.gregs[REG_ERR] >> 1) & 1),
                                             (uint32_t)(a - r->base), (uint64_t)uc->uc_mcontext.gregs[REG_RIP] };
            mprotect(r->base, r->size, PROT_READ | PROT_WRITE);
            tr_pending = i;
            uc->uc_mcontext.gregs[REG_EFL] |= 0x100; /* single step */
            return;
        }
    }
    tr_crash_rip = uc->uc_mcontext.gregs[REG_RIP];
    tr_crash_addr = (uint64_t)a;
    if (tr_jmp) siglongjmp(*tr_jmp, 1);
    _exit(99);
}
static void tr_trap(int sig, siginfo_t *si, void *uc_) {
    ucontext_t *uc = uc_;
    uc->uc_mcontext.gregs[REG_EFL] &= ~0x100;
    if (tr_pending >= 0 && tr_enabled) mprotect(tr_regions[tr_pending].base, tr_regions[tr_pending].size, PROT_NONE);
    tr_pending = -1;
}
static void tr_install(void) {
    tr_log = calloc(TR_MAX_LOG, sizeof *tr_log);
    struct sigaction sa = {0};
    sa.sa_sigaction = tr_segv; sa.sa_flags = SA_SIGINFO | SA_NODEFER; sigaction(SIGSEGV, &sa, NULL);
    sa.sa_sigaction = tr_trap; sigaction(SIGTRAP, &sa, NULL);
}
