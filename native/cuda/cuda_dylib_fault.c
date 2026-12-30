// SPDX-License-Identifier: GPL-3.0-only AND MIT
// Parts adapted from nvdriver (https://github.com/nvdriver/nvdriver, commit a91d49e4):
// tools/cuda_rc_recovery_parity.c, tools/cuda_soak_fault_lifecycle_test.c, tools/uvm_replayable_fault_test.c.
// Copyright (c) 2026 QuixiAI / Eric Hartford, MIT License (LICENSES/nvdriver-MIT.txt).
/* What CUDA does on this machine when things go wrong, through libcuda.dylib. Each test runs the card from processes
 * of its own, so that the one that reports never touches CUDA and survives whatever happens to them.
 *   paginas  unified memory under a storm of page faults: 16384 pages of 4 KiB, all faulting at once, three rounds,
 *            every word checked. No error is provoked: a page fault is how unified memory works.
 *   matar    a process is killed (SIGKILL) while its kernel runs; a new process must run right after. The kernel
 *            ends by itself after 10 s, so the card is not left busy whatever the driver does.
 *   ilegal   REAL GPU FAULT (an Xid): a kernel writes to an address nothing is mapped at. CUDA must say 700, a new
 *            process must work, and another process that was using the card all along must not notice.
 * No argument: paginas. "matar" and "ilegal" only when named: tools/pruebas/cuda-fallos.sh asks first. */
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <spawn.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
extern char **environ;
/* declared by hand, as cuda_dylib_gpu.c does: no SDK header is needed to build this */
typedef int CUresult; typedef int CUdevice; typedef void *CUcontext, *CUmodule, *CUfunction, *CUstream; typedef unsigned long long CUdeviceptr;
enum { CUDA_ERROR_NOT_READY = 600, CUDA_ERROR_ILLEGAL_ADDRESS = 700, CU_MEM_ATTACH_GLOBAL = 1 };
CUresult cuInit(unsigned); CUresult cuDeviceGet(CUdevice *, int); CUresult cuGetErrorName(CUresult, const char **);
CUresult cuCtxCreate_v2(CUcontext *, unsigned, CUdevice); CUresult cuCtxDestroy_v2(CUcontext); CUresult cuCtxSynchronize(void);
CUresult cuModuleLoadData(CUmodule *, const void *); CUresult cuModuleGetFunction(CUfunction *, CUmodule, const char *);
CUresult cuMemAlloc_v2(CUdeviceptr *, size_t); CUresult cuMemAllocManaged(CUdeviceptr *, size_t, unsigned); CUresult cuMemFree_v2(CUdeviceptr);
CUresult cuMemcpyDtoH_v2(void *, CUdeviceptr, size_t); CUresult cuStreamQuery(CUstream);
CUresult cuLaunchKernel(CUfunction, unsigned, unsigned, unsigned, unsigned, unsigned, unsigned, unsigned, CUstream, void **, void **);

#define CU(call) do { CUresult e_ = (call); if (e_) { const char *n_ = "?"; cuGetErrorName(e_, &n_); printf("CHILD REFUSED %s = %d (%s)\n", #call, (int)e_, n_); return 4; } } while (0)
enum { PAGE_WORDS = 1024, ROUNDS = 3, SPIN_SECONDS = 10 };
#ifndef FAULT_PAGES
#define FAULT_PAGES 16384        /* 64 MiB; the host test builds this file with fewer */
#endif
#ifndef FAULT_WAIT_MS
#define FAULT_WAIT_MS 90000      /* the longest the parent waits for a process before it kills it */
#endif

#define HEAD ".version 7.0\n.target sm_70\n.address_size 64\n"
static const char PTX[] = HEAD
    /* word i of dst = i * 2654435761 ^ seed */
    ".visible .entry fill(.param .u64 p_dst, .param .u32 p_count, .param .u32 p_seed) {\n"
    " .reg .u32 %r<8>; .reg .u64 %rd<4>; .reg .pred %p<2>;\n"
    " ld.param.u64 %rd1, [p_dst]; ld.param.u32 %r1, [p_count]; ld.param.u32 %r2, [p_seed];\n"
    " mov.u32 %r3, %ctaid.x; mov.u32 %r4, %ntid.x; mov.u32 %r5, %tid.x; mad.lo.u32 %r6, %r3, %r4, %r5;\n"
    " setp.ge.u32 %p1, %r6, %r1; @%p1 bra DONE;\n"
    " mul.lo.u32 %r7, %r6, 2654435761; xor.b32 %r7, %r7, %r2;\n"
    " mul.wide.u32 %rd2, %r6, 4; add.u64 %rd3, %rd1, %rd2; st.global.u32 [%rd3], %r7;\n"
    "DONE: ret; }\n"
    ".visible .entry illegal(.param .u64 p_bad) {\n"
    " .reg .u32 %r<2>; .reg .u64 %rd<2>;\n"
    " ld.param.u64 %rd1, [p_bad]; mov.u32 %r1, 0xDEADBEEF; st.global.u32 [%rd1], %r1; ret; }\n"
    /* runs for p_ns nanoseconds of the card's own timer, then writes 1 */
    ".visible .entry spin(.param .u64 p_out, .param .u64 p_ns) {\n"
    " .reg .u32 %r<2>; .reg .u64 %rd<6>; .reg .pred %p<2>;\n"
    " ld.param.u64 %rd1, [p_out]; ld.param.u64 %rd2, [p_ns]; mov.u64 %rd3, %globaltimer;\n"
    "LOOP: mov.u64 %rd4, %globaltimer; sub.u64 %rd5, %rd4, %rd3; setp.lt.u64 %p1, %rd5, %rd2; @%p1 bra LOOP;\n"
    " mov.u32 %r1, 1; st.global.u32 [%rd1], %r1; ret; }\n"
    /* block b owns page b: each of its 256 threads rewrites 4 of the page's words, and the block adds b + 1 to sum */
    ".visible .entry pages(.param .u64 p_base, .param .u64 p_sum) {\n"
    " .reg .u32 %r<10>; .reg .u64 %rd<6>; .reg .pred %p<3>;\n"
    " ld.param.u64 %rd1, [p_base]; ld.param.u64 %rd2, [p_sum];\n"
    " mov.u32 %r1, %ctaid.x; mov.u32 %r2, %tid.x; shl.b32 %r3, %r1, 10; add.u32 %r3, %r3, %r2; mov.u32 %r6, 0;\n"
    "LOOP: mul.wide.u32 %rd3, %r3, 4; add.u64 %rd4, %rd1, %rd3;\n"
    " ld.global.u32 %r4, [%rd4]; add.u32 %r4, %r4, %r1; xor.b32 %r4, %r4, 0xA5A55A5A; st.global.u32 [%rd4], %r4;\n"
    " add.u32 %r3, %r3, 256; add.u32 %r6, %r6, 1; setp.lt.u32 %p1, %r6, 4; @%p1 bra LOOP;\n"
    " setp.ne.u32 %p2, %r2, 0; @%p2 bra DONE;\n"
    " add.u32 %r7, %r1, 1; atom.global.add.u32 %r8, [%rd2], %r7;\n"
    "DONE: ret; }\n";

static double now_s(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec + (double)t.tv_nsec / 1e9; }

/* ---- the processes that use the card ---- */

static CUmodule mod;
static int start(CUcontext *ctx)
{
    CUdevice dev = 0;
    CU(cuInit(0)); CU(cuDeviceGet(&dev, 0)); CU(cuCtxCreate_v2(ctx, 0, dev)); CU(cuModuleLoadData(&mod, PTX));
    return 0;
}

/* 4096 words written by the card and read back: the number of right ones, or a negative CUresult */
static int healthy(uint32_t seed)
{
    enum { N = 4096 };
    static uint32_t host[N];
    CUfunction f; CUdeviceptr d = 0; unsigned n = N, s = seed; void *par[] = { &d, &n, &s };
    CUresult e = cuModuleGetFunction(&f, mod, "fill");
    if (!e) e = cuMemAlloc_v2(&d, sizeof host);
    if (!e) e = cuLaunchKernel(f, N / 256, 1, 1, 256, 1, 1, 0, NULL, par, NULL);
    if (!e) e = cuCtxSynchronize();
    if (!e) e = cuMemcpyDtoH_v2(host, d, sizeof host);
    if (d) cuMemFree_v2(d);
    if (e) return -(int)e;
    int good = 0;
    for (uint32_t i = 0; i < N; i++) good += host[i] == ((i * 2654435761u) ^ seed);
    return good;
}

static int child_healthy(uint32_t seed)
{
    CUcontext ctx;
    if (start(&ctx)) return 4;
    const int good = healthy(seed);
    printf("CHILD HEALTHY %s words %d/4096\n", good == 4096 ? "PASS" : "FAIL", good);
    return good != 4096;
}

static int child_pages(void)
{
    CUcontext ctx;
    if (start(&ctx)) return 4;
    const size_t words = (size_t)FAULT_PAGES * PAGE_WORDS;
    CUfunction f; CUdeviceptr d = 0, ds = 0;
    CU(cuModuleGetFunction(&f, mod, "pages"));
    CU(cuMemAllocManaged(&d, words * 4, CU_MEM_ATTACH_GLOBAL)); CU(cuMemAllocManaged(&ds, 4096, CU_MEM_ATTACH_GLOBAL));
    volatile uint32_t *w = (volatile uint32_t *)(uintptr_t)d, *sum = (volatile uint32_t *)(uintptr_t)ds;
    double slowest = 0; size_t bad = 0;
    const uint32_t want_sum = (uint32_t)((uint64_t)FAULT_PAGES * (FAULT_PAGES + 1) / 2);
    for (int r = 0; r < ROUNDS && !bad; r++) {
        for (size_t i = 0; i < words; i++) w[i] = (uint32_t)i * 0x9e3779b1u + (uint32_t)r;   /* pages back to the CPU */
        sum[0] = 0;
        void *par[] = { &d, &ds };
        const double t0 = now_s();
        CU(cuLaunchKernel(f, FAULT_PAGES, 1, 1, 256, 1, 1, 0, NULL, par, NULL));
        CU(cuCtxSynchronize());
        const double t = now_s() - t0;
        if (t > slowest) slowest = t;
        for (size_t i = 0; i < words; i++)
            bad += w[i] != ((((uint32_t)i * 0x9e3779b1u + (uint32_t)r) + (uint32_t)(i / PAGE_WORDS)) ^ 0xA5A55A5Au);
        if (sum[0] != want_sum) bad++;
    }
    CU(cuMemFree_v2(d)); CU(cuMemFree_v2(ds)); CU(cuCtxDestroy_v2(ctx));
    printf("CHILD PAGES %s %d pages, %d rounds, wrong words %zu, slowest kernel %.2f s\n", bad ? "FAIL" : "PASS", FAULT_PAGES, ROUNDS, bad, slowest);
    return bad != 0;
}

static int child_spin(void)
{
    CUcontext ctx;
    if (start(&ctx)) return 4;
    CUfunction f; CUdeviceptr d = 0; unsigned long long ns = SPIN_SECONDS * 1000000000ull; void *par[] = { &d, &ns };
    CU(cuModuleGetFunction(&f, mod, "spin")); CU(cuMemAlloc_v2(&d, 4));
    CU(cuLaunchKernel(f, 1, 1, 1, 1, 1, 1, 0, NULL, par, NULL));
    usleep(500000);
    const CUresult q = cuStreamQuery(NULL);
    if (q != CUDA_ERROR_NOT_READY) { printf("CHILD SPIN FAIL the kernel is not running (cuStreamQuery = %d)\n", (int)q); return 1; }
    printf("CHILD SPIN READY\n");
    cuCtxSynchronize();
    printf("CHILD SPIN FAIL not killed\n");
    return 1;
}

static int child_illegal(void)
{
    CUcontext ctx, ctx2;
    if (start(&ctx)) return 4;
    if (healthy(1) != 4096) { printf("CHILD ILLEGAL FAIL the card does not work before the fault\n"); return 1; }
    CUfunction f; unsigned long long bad = 0x000000deadbe0000ull; void *par[] = { &bad };
    CU(cuModuleGetFunction(&f, mod, "illegal"));
    const double t0 = now_s();
    CUresult e = cuLaunchKernel(f, 1, 1, 1, 1, 1, 1, 0, NULL, par, NULL);
    if (!e) e = cuCtxSynchronize();
    const double t = now_s() - t0;
    const int reported = e == CUDA_ERROR_ILLEGAL_ADDRESS;
    printf("CHILD ILLEGAL %s the write gave %d after %.1f s (wanted 700)\n", reported ? "PASS" : "FAIL", (int)e, t);
    fflush(stdout);
    /* CUDA documents this process as unusable after such a fault; what it does is said, and is no part of the verdict */
    cuCtxDestroy_v2(ctx);
    CUdevice dev = 0; int again = -1;
    if (!cuDeviceGet(&dev, 0) && !(e = cuCtxCreate_v2(&ctx2, 0, dev))) {
        if (!(e = cuModuleLoadData(&mod, PTX))) again = healthy(2);
        cuCtxDestroy_v2(ctx2);
    }
    printf("CHILD SAMEPROC INFO new context in the same process: %s (rc %d, words %d)\n", again == 4096 ? "works" : "does not work", (int)e, again);
    return !reported;
}

/* runs healthy kernels until its stdin is closed */
static int child_neighbour(void)
{
    CUcontext ctx;
    if (start(&ctx)) return 4;
    long passes = 0, wrong = 0; struct pollfd in = { 0, POLLIN, 0 };
    for (;;) {
        const int good = healthy(100 + (uint32_t)passes);
        if (good != 4096) wrong++;
        if (!passes++) printf("CHILD NEIGHBOUR READY\n");
        if (wrong || poll(&in, 1, 50) != 0) break;
    }
    printf("CHILD NEIGHBOUR %s %ld passes, %ld wrong\n", wrong ? "FAIL" : "PASS", passes, wrong);
    return wrong != 0;
}

/* ---- the process that reports ---- */

struct child { pid_t pid; int out, in; char buf[4096]; size_t len; };

static int spawn(struct child *c, const char *self, const char *what)
{
    int o[2], i[2]; posix_spawn_file_actions_t fa;
    memset(c, 0, sizeof *c);
    if (pipe(o)) return -1;
    if (pipe(i)) { close(o[0]); close(o[1]); return -1; }
    posix_spawn_file_actions_init(&fa);
    posix_spawn_file_actions_adddup2(&fa, i[0], 0); posix_spawn_file_actions_adddup2(&fa, o[1], 1);
    posix_spawn_file_actions_addclose(&fa, i[0]); posix_spawn_file_actions_addclose(&fa, i[1]);
    posix_spawn_file_actions_addclose(&fa, o[0]); posix_spawn_file_actions_addclose(&fa, o[1]);
    char *av[] = { (char *)self, (char *)what, NULL };
    const int e = posix_spawn(&c->pid, self, &fa, NULL, av, environ);
    posix_spawn_file_actions_destroy(&fa); close(o[1]); close(i[0]);
    if (e) { close(o[0]); close(i[1]); printf("CUDA_FAULT spawn FAIL %s: %s\n", self, strerror(e)); return -1; }
    c->out = o[0]; c->in = i[1];
    fcntl(c->out, F_SETFD, FD_CLOEXEC); fcntl(c->in, F_SETFD, FD_CLOEXEC);   /* a later child must not hold them */
    return 0;
}

/* reads until a line has `mark` (1), the child closes (0) or `ms` pass (-1); every line is printed as it arrives */
static int listen_for(struct child *c, const char *mark, int ms)
{
    const double until = now_s() + ms / 1000.0;
    for (;;) {
        char *nl;
        while ((nl = memchr(c->buf, '\n', c->len))) {
            *nl = 0;
            printf("  %s\n", c->buf);
            const int hit = mark && strstr(c->buf, mark);
            c->len -= (size_t)(nl - c->buf) + 1; memmove(c->buf, nl + 1, c->len);
            if (hit) return 1;
        }
        if (c->len == sizeof c->buf) c->len = 0;
        const double left = until - now_s();
        struct pollfd p = { c->out, POLLIN, 0 };
        if (left <= 0 || poll(&p, 1, (int)(left * 1000) + 1) == 0) return -1;
        const ssize_t n = read(c->out, c->buf + c->len, sizeof c->buf - c->len);
        if (n <= 0) return 0;
        c->len += (size_t)n;
    }
}

/* waits for the child to end: its exit status, 128 + signal, or 124 after `ms` (and it is killed) */
static int finish(struct child *c, int ms)
{
    int st = 0, late = 0;
    if (c->in >= 0) { close(c->in); c->in = -1; }
    if (listen_for(c, NULL, ms) < 0) { late = 1; kill(c->pid, SIGKILL); }
    const double until = now_s() + 30;
    while (waitpid(c->pid, &st, WNOHANG) == 0) {
        if (now_s() > until) { printf("CUDA_FAULT process %d does not die: stuck in the kernel\n", (int)c->pid); close(c->out); return 124; }
        usleep(10000);
    }
    close(c->out);
    if (late) return 124;
    return WIFEXITED(st) ? WEXITSTATUS(st) : 128 + WTERMSIG(st);
}

static int run(const char *self, const char *what, int ms)
{
    struct child c;
    return spawn(&c, self, what) ? 125 : finish(&c, ms);
}

static int verdict(const char *name, int ok, const char *detail)
{
    printf("CUDA_FAULT %s %s %s\n", name, ok ? "PASS" : "FAIL", detail);
    return !ok;
}

static int test_pages(const char *self)
{
    const int k = run(self, "-pages", FAULT_WAIT_MS);
    char d[96]; snprintf(d, sizeof d, "(status %d)", k);
    return verdict("paginas", k == 0, d);
}

static int test_kill(const char *self)
{
    struct child c; char d[200];
    if (spawn(&c, self, "-spin")) return 1;
    const int ready = listen_for(&c, "SPIN READY", FAULT_WAIT_MS);
    if (ready != 1) { const int k = finish(&c, 1000); snprintf(d, sizeof d, "the kernel never ran (status %d)", k); return verdict("matar", 0, d); }
    const double t0 = now_s();
    kill(c.pid, SIGKILL);
    const int k = finish(&c, FAULT_WAIT_MS);
    const double died = now_s() - t0;
    const int after = run(self, "-healthy", FAULT_WAIT_MS);
    const double back = now_s() - t0;
    snprintf(d, sizeof d, "killed process gone in %.1f s (status %d), a new process %s %.1f s after the kill; %s", died, k, after ? "FAILS" : "works", back,
             died < SPIN_SECONDS / 2 ? "the driver cut its kernel" : "the driver waited for its kernel to end");
    return verdict("matar", k == 128 + SIGKILL && !after, d);
}

static int test_illegal(const char *self)
{
    struct child nb; char d[200];
    if (spawn(&nb, self, "-neighbour")) return 1;
    if (listen_for(&nb, "NEIGHBOUR READY", FAULT_WAIT_MS) != 1) { const int k = finish(&nb, 1000); snprintf(d, sizeof d, "the neighbour never ran (status %d): nothing is provoked", k); return verdict("ilegal", 0, d); }
    const int faulty = run(self, "-illegal", FAULT_WAIT_MS);
    const int after = run(self, "-healthy", FAULT_WAIT_MS);
    sleep(1);
    const int neighbour = finish(&nb, FAULT_WAIT_MS);   /* closes its stdin: it stops and says how it went */
    snprintf(d, sizeof d, "faulting process %s, a new process %s, the neighbour %s", faulty ? "did not report 700" : "got 700", after ? "FAILS" : "works",
             neighbour ? "was HIT by it" : "did not notice");
    return verdict("ilegal", !faulty && !after && !neighbour, d);
}

int main(int argc, char **argv)
{
    setvbuf(stdout, NULL, _IOLBF, 0);
    signal(SIGPIPE, SIG_IGN);
    const char *what = argc > 1 ? argv[1] : "paginas";
    if (what[0] == '-') {
        if (!strcmp(what, "-ptx")) { fputs(PTX, stdout); return 0; }
        alarm((FAULT_WAIT_MS + 999) / 1000 + 5);   /* a child never outlives its parent's patience */
        if (!strcmp(what, "-healthy")) return child_healthy(7);
        if (!strcmp(what, "-pages")) return child_pages();
        if (!strcmp(what, "-spin")) return child_spin();
        if (!strcmp(what, "-illegal")) return child_illegal();
        if (!strcmp(what, "-neighbour")) return child_neighbour();
        return 2;
    }
    if (!strcmp(what, "paginas")) return test_pages(argv[0]);
    if (!strcmp(what, "matar")) return test_kill(argv[0]);
    if (!strcmp(what, "ilegal")) return test_illegal(argv[0]);
    printf("usage: %s [paginas | matar | ilegal]\n", argv[0]);
    return 2;
}
