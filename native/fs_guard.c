#if !defined(__APPLE__)
#define _GNU_SOURCE
#endif
#include "fs_guard.h"
#include <errno.h>
#include <pthread.h>
#include <signal.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>
#if defined(__linux__)
#include <ucontext.h>
#include <sys/random.h>
#elif defined(__APPLE__)
#include <sys/ucontext.h>
#endif

#define GUARD_OFFSET 0x28u
#define MAXRANGE 64
static struct { uintptr_t lo, hi; } range[MAXRANGE];
static _Atomic unsigned nrange;
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static uint64_t canary;
static _Atomic unsigned long served;
static struct sigaction old_action;
static int installed;

static unsigned parity_even(uint64_t v) { v &= 0xff; v ^= v >> 4; v ^= v >> 2; v ^= v >> 1; return !(v & 1); }
static uint64_t logic_flags(uint64_t f, uint64_t r) {
    f &= ~(uint64_t)0x8d5;   /* CF PF AF ZF SF OF */
    if (!r) f |= 0x40;
    if (r >> 63) f |= 0x80;
    if (parity_even(r)) f |= 0x4;
    return f;
}
static uint64_t sub_flags(uint64_t f, uint64_t a, uint64_t b, uint64_t r) {
    f = logic_flags(f, r);
    if (a < b) f |= 0x1;
    if ((a ^ b ^ r) & 0x10) f |= 0x10;
    if (((a ^ b) & (a ^ r)) >> 63) f |= 0x800;
    return f;
}
unsigned nvg_fsguard_step(const uint8_t *ip, uint64_t value, uint64_t regs[16], uint64_t *rflags) {
    /* 64 REX.W op /r with mod=00 rm=100, SIB 25 (no base, no index), disp32 = 0x28: OP r64, %fs:0x28 */
    if (ip[0] != 0x64 || (ip[1] & 0xf8) != 0x48 || (ip[1] & 3) || (ip[3] & 0xc7) != 0x04 || ip[4] != 0x25 ||
        ip[5] != GUARD_OFFSET || ip[6] || ip[7] || ip[8]) return 0;
    unsigned r = ((ip[1] & 4) ? 8u : 0u) | ((ip[3] >> 3) & 7u);
    uint64_t a = regs[r], res;
    switch (ip[2]) {
    case 0x8b: regs[r] = value; break;                                         /* mov */
    case 0x33: res = a ^ value; regs[r] = res; *rflags = logic_flags(*rflags, res); break;   /* xor */
    case 0x2b: res = a - value; regs[r] = res; *rflags = sub_flags(*rflags, a, value, res); break;   /* sub */
    case 0x3b: res = a - value; *rflags = sub_flags(*rflags, a, value, res); break;           /* cmp */
    default: return 0;
    }
    return 9;
}
uint64_t nvg_fsguard_canary(void) { return canary; }
unsigned long nvg_fsguard_served(void) { return atomic_load(&served); }

#if defined(__x86_64__) && defined(__APPLE__)
#define CTX(uc) (&((ucontext_t *)(uc))->uc_mcontext->__ss)
static void ctx_get(void *uc, uint64_t g[16], uint64_t *ip, uint64_t *fl) {
    g[0]=CTX(uc)->__rax; g[1]=CTX(uc)->__rcx; g[2]=CTX(uc)->__rdx; g[3]=CTX(uc)->__rbx; g[4]=CTX(uc)->__rsp; g[5]=CTX(uc)->__rbp;
    g[6]=CTX(uc)->__rsi; g[7]=CTX(uc)->__rdi; g[8]=CTX(uc)->__r8; g[9]=CTX(uc)->__r9; g[10]=CTX(uc)->__r10; g[11]=CTX(uc)->__r11;
    g[12]=CTX(uc)->__r12; g[13]=CTX(uc)->__r13; g[14]=CTX(uc)->__r14; g[15]=CTX(uc)->__r15; *ip=CTX(uc)->__rip; *fl=CTX(uc)->__rflags;
}
static void ctx_put(void *uc, const uint64_t g[16], uint64_t ip, uint64_t fl) {
    CTX(uc)->__rax=g[0]; CTX(uc)->__rcx=g[1]; CTX(uc)->__rdx=g[2]; CTX(uc)->__rbx=g[3]; CTX(uc)->__rbp=g[5];
    CTX(uc)->__rsi=g[6]; CTX(uc)->__rdi=g[7]; CTX(uc)->__r8=g[8]; CTX(uc)->__r9=g[9]; CTX(uc)->__r10=g[10]; CTX(uc)->__r11=g[11];
    CTX(uc)->__r12=g[12]; CTX(uc)->__r13=g[13]; CTX(uc)->__r14=g[14]; CTX(uc)->__r15=g[15]; CTX(uc)->__rip=ip; CTX(uc)->__rflags=fl;
}
#define HAVE_CTX 1
#elif defined(__x86_64__) && defined(__linux__)
static const int greg[16] = { REG_RAX, REG_RCX, REG_RDX, REG_RBX, REG_RSP, REG_RBP, REG_RSI, REG_RDI,
                              REG_R8, REG_R9, REG_R10, REG_R11, REG_R12, REG_R13, REG_R14, REG_R15 };
static void ctx_get(void *uc, uint64_t g[16], uint64_t *ip, uint64_t *fl) {
    greg_t *r = ((ucontext_t *)uc)->uc_mcontext.gregs;
    for (int i = 0; i < 16; i++) g[i] = (uint64_t)r[greg[i]];
    *ip = (uint64_t)r[REG_RIP]; *fl = (uint64_t)r[REG_EFL];
}
static void ctx_put(void *uc, const uint64_t g[16], uint64_t ip, uint64_t fl) {
    greg_t *r = ((ucontext_t *)uc)->uc_mcontext.gregs;
    for (int i = 0; i < 16; i++) if (i != 4) r[greg[i]] = (greg_t)g[i];
    r[REG_RIP] = (greg_t)ip; r[REG_EFL] = (greg_t)fl;
}
#define HAVE_CTX 1
#else
#define HAVE_CTX 0
#endif

int nvg_fsguard_fault(uintptr_t addr, void *uc) {
#if HAVE_CTX
    if (addr != GUARD_OFFSET || !uc) return -1;
    uint64_t g[16], ip, fl;
    ctx_get(uc, g, &ip, &fl);
    unsigned n = atomic_load(&nrange), k;
    for (k = 0; k < n; k++) if (ip >= range[k].lo && ip < range[k].hi && range[k].hi - ip >= 10) break;
    if (k == n) return -1;
    unsigned len = nvg_fsguard_step((const uint8_t *)(uintptr_t)ip, canary, g, &fl);
    if (!len) return -1;
    ctx_put(uc, g, ip + len, fl);
    atomic_fetch_add(&served, 1);
    return 0;
#else
    (void)addr; (void)uc; return -1;
#endif
}
static void on_fault(int sig, siginfo_t *info, void *uc) {
    int saved = errno;
    if (info && nvg_fsguard_fault((uintptr_t)info->si_addr, uc) == 0) { errno = saved; return; }
    errno = saved;
    if ((old_action.sa_flags & SA_SIGINFO) && old_action.sa_sigaction) { old_action.sa_sigaction(sig, info, uc); return; }
    if (old_action.sa_handler == SIG_IGN) return;
    if (old_action.sa_handler != SIG_DFL && old_action.sa_handler) { old_action.sa_handler(sig); return; }
    /* default action: restore it and return; the access faults again and ends the process as it would have */
    struct sigaction dfl; memset(&dfl, 0, sizeof dfl); dfl.sa_handler = SIG_DFL; sigemptyset(&dfl.sa_mask);
    sigaction(sig, &dfl, NULL);
}
static uint64_t make_canary(void) {
    uint64_t v = 0;
#if defined(__APPLE__)
    arc4random_buf(&v, sizeof v);
#elif defined(__linux__)
    if (getrandom(&v, sizeof v, 0) != (ssize_t)sizeof v) v = 0x9e3779b97f4a7c15ull ^ (uintptr_t)&v;
#endif
    return v & ~(uint64_t)0xff;   /* glibc's shape: a zero low byte stops string overruns from copying it */
}
int nvg_fsguard_register(uintptr_t base, size_t size) {
    if (!base || !size || base + size < base) return EINVAL;
    int rc = 0;
    pthread_mutex_lock(&lock);
    unsigned n = atomic_load(&nrange), k;
    for (k = 0; k < n; k++) if (range[k].lo == base && range[k].hi == base + size) break;
    if (k == n) {
        if (n == MAXRANGE) rc = ENOSPC;
        else {
            if (!canary) canary = make_canary();
            if (!installed) {
                struct sigaction sa; memset(&sa, 0, sizeof sa);
                sa.sa_sigaction = on_fault; sa.sa_flags = SA_SIGINFO | SA_NODEFER; sigemptyset(&sa.sa_mask);
                if (sigaction(SIGSEGV, &sa, &old_action)) rc = errno ? errno : EINVAL; else installed = 1;
            }
            if (!rc) { range[n].lo = base; range[n].hi = base + size; atomic_store(&nrange, n + 1); }
        }
    }
    pthread_mutex_unlock(&lock);
    return rc;
}
