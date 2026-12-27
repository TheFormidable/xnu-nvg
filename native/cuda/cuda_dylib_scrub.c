/* GPU check that device memory does not carry one process's data to the next, through libcuda.dylib, with native
 * processes, one after the other:
 *   fill        reserves half of the card's memory and 6 blocks more with cuMemAlloc, writes a pattern in every word,
 *               reads the ends of each block back, frees everything and leaves
 *   fill keep   the same, and leaves with all of it reserved and its context alive: what a killed process leaves
 *   check N     reserves as much, writes nothing, reads all of it and counts the words that carry the pattern and the
 *               words that are not zero. Both have to be none. N: the MiB the process before wrote
 * Two processes that each hold more than half of the card share memory wherever the driver puts their blocks: at
 * least written + read - the card's total, which check prints (12 blocks and more: 768 MiB with blocks of 64 MiB).
 * That count needs no guess about where blocks go or what other programs hold. A process reserves nothing unless
 * that leaves 16 blocks (1 GiB) of free memory for everything else on the card, and waits up to 30 s for the free
 * memory first: what a process that has just left held may take a moment to come back. Without it the run proves
 * nothing and says SKIP.
 * No argument: fill, check, fill keep, check, and the verdict.
 * fill also frees one block and reserves it again itself: whether the pattern is still there is printed and is no
 * part of the verdict (the driver may give a process its own memory back as it left it). */
#include <spawn.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
extern char **environ;
typedef unsigned long long dptr;
int cuInit(unsigned); int cuDeviceGet(int *, int); int cuDevicePrimaryCtxRetain(void **, int); int cuDevicePrimaryCtxRelease_v2(int);
int cuCtxSetCurrent(void *); int cuCtxSynchronize(void); int cuMemGetInfo_v2(size_t *, size_t *); int cuMemAlloc_v2(dptr *, size_t);
int cuMemFree_v2(dptr); int cuMemsetD32_v2(dptr, unsigned, size_t); int cuMemcpyDtoH_v2(void *, dptr, size_t); int cuGetErrorName(int, const char **);
#define CU(call) do { int e_ = (call); if (e_) { const char *n_ = "?"; cuGetErrorName(e_, &n_); printf("CUDA_SCRUB %s REFUSED %s = %d (%s)\n", who, #call, e_, n_); return 4; } } while (0)
#ifndef SCRUB_BLOCK_MIB
#define SCRUB_BLOCK_MIB 64   /* the host test builds this file with 1 */
#endif
#ifndef SCRUB_POLL_MS
#define SCRUB_POLL_MS 500    /* and with 1 */
#endif
enum { MAX_BLOCKS = 2048, PIECE_MIB = SCRUB_BLOCK_MIB < 32 ? SCRUB_BLOCK_MIB : 32, SHARED_BLOCKS = 12, LEFT_BLOCKS = 16, POLLS = 60 };
static const uint32_t PATTERN = 0x5c2b1ed5u;
static const size_t BLOCK = (size_t)SCRUB_BLOCK_MIB << 20, PIECE = (size_t)PIECE_MIB << 20;
static dptr blocks[MAX_BLOCKS];
static int nblocks, dev = -1;
static size_t free_mib, total_mib;
static char waited[40];   /* " (waited 1.5 s for it)" when the free memory was not there at once */
static uint32_t *piece;

static double now_s(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec + (double)t.tv_nsec / 1e9; }

/* the context, the free memory and the blocks, not written */
static int reserve(const char *who)
{
    void *ctx = NULL; size_t fr = 0, tot = 0, n = 0; int polls = 0;
    const struct timespec poll = { SCRUB_POLL_MS / 1000, (long)(SCRUB_POLL_MS % 1000) * 1000000 };
    if (!(piece = malloc(PIECE))) { printf("CUDA_SCRUB %s FAIL no host memory\n", who); return 2; }
    CU(cuInit(0)); CU(cuDeviceGet(&dev, 0)); CU(cuDevicePrimaryCtxRetain(&ctx, dev)); CU(cuCtxSetCurrent(ctx));
    for (;; polls++) {
        CU(cuMemGetInfo_v2(&fr, &tot));
        n = (tot + (SHARED_BLOCKS + 2) * BLOCK - 1) / (2 * BLOCK);   /* two of these are the card and SHARED_BLOCKS more */
        if (fr / BLOCK >= n + LEFT_BLOCKS || polls == POLLS) break;
        nanosleep(&poll, NULL);
    }
    free_mib = fr >> 20; total_mib = tot >> 20;
    if (n > MAX_BLOCKS || fr / BLOCK < n + LEFT_BLOCKS) {
        printf("CUDA_SCRUB %s SKIP free %zu MiB of %zu MiB (waited %.1f s for it): a certain overlap takes %zu MiB a process and at least %d MiB left free\n",
               who, free_mib, total_mib, polls * (SCRUB_POLL_MS / 1000.0), n * SCRUB_BLOCK_MIB, LEFT_BLOCKS * SCRUB_BLOCK_MIB);
        return 3;
    }
    if (polls) snprintf(waited, sizeof waited, " (waited %.1f s for it)", polls * (SCRUB_POLL_MS / 1000.0));
    for (nblocks = 0; nblocks < (int)n; nblocks++) CU(cuMemAlloc_v2(&blocks[nblocks], BLOCK));
    return 0;
}

/* bytes of device memory read into the host and counted: the words with the pattern and the words that are not zero */
static int count(const char *who, dptr d, size_t bytes, unsigned long long *pattern, unsigned long long *not_zero)
{
    for (size_t off = 0; off < bytes; off += PIECE) {
        const size_t n = bytes - off < PIECE ? bytes - off : PIECE;
        unsigned long long p = 0, z = 0;
        CU(cuMemcpyDtoH_v2(piece, d + off, n));
        for (size_t i = 0; i < n / 4; i++) { p += piece[i] == PATTERN; z += piece[i] != 0; }
        *pattern += p; *not_zero += z;
    }
    return 0;
}

static int release(const char *who)
{
    for (int i = 0; i < nblocks; i++) CU(cuMemFree_v2(blocks[i]));
    CU(cuCtxSetCurrent(NULL)); CU(cuDevicePrimaryCtxRelease_v2(dev));
    return 0;
}

static int fill(int keep)
{
    const char *who = keep ? "fill-keep" : "fill"; int k = reserve(who);
    if (k) return k;
    const size_t end = BLOCK < ((size_t)1 << 20) ? BLOCK : (size_t)1 << 20;   /* the first and the last MiB of each block */
    unsigned long long good = 0, nz = 0, again = 0, sampled = 0;
    for (int i = 0; i < nblocks; i++) CU(cuMemsetD32_v2(blocks[i], PATTERN, BLOCK / 4));
    CU(cuCtxSynchronize());
    for (int i = 0; i < nblocks; i++) {
        if ((k = count(who, blocks[i], end, &good, &nz)) || (k = count(who, blocks[i] + BLOCK - end, end, &good, &nz))) return k;
        sampled += 2 * end / 4;
    }
    /* one block freed and reserved again by this same process, read before it is written again */
    CU(cuMemFree_v2(blocks[nblocks - 1])); blocks[nblocks - 1] = 0; CU(cuMemAlloc_v2(&blocks[nblocks - 1], BLOCK));
    nz = 0; if ((k = count(who, blocks[nblocks - 1], BLOCK, &again, &nz))) return k;
    CU(cuMemsetD32_v2(blocks[nblocks - 1], PATTERN, BLOCK / 4)); CU(cuCtxSynchronize());
    const int ok = good == sampled;
    printf("CUDA_SCRUB %s %s free %zu MiB of %zu MiB%s, %d blocks of %d MiB = %zu MiB written, pattern in %llu/%llu sampled words; "
           "a block freed and reserved again here: pattern in %llu, not zero %llu of %zu words; %s\n",
           who, ok ? "PASS" : "FAIL", free_mib, total_mib, waited, nblocks, SCRUB_BLOCK_MIB, (size_t)nblocks * SCRUB_BLOCK_MIB, good, sampled,
           again, nz, BLOCK / 4, keep ? "leaves with it reserved" : "frees it and leaves");
    fflush(stdout);
    if (keep) _exit(!ok);   /* no free, no context release, no exit handlers */
    if ((k = release(who))) return k;
    return !ok;
}

/* written: what the process before wrote, in MiB */
static int check(size_t written)
{
    const char *who = "check"; int k = reserve(who);
    if (k) return k;
    unsigned long long pattern = 0, nz = 0; const double t0 = now_s();
    for (int i = 0; i < nblocks; i++) if ((k = count(who, blocks[i], BLOCK, &pattern, &nz))) return k;
    const double s = now_s() - t0;
    const size_t mine = (size_t)nblocks * SCRUB_BLOCK_MIB;
    const long long sure = (long long)written + (long long)mine - (long long)total_mib;   /* MiB the two share at least */
    if ((k = release(who))) return k;
    const char *v = sure <= 0 ? "SKIP" : pattern || nz ? "FAIL" : "PASS";
    printf("CUDA_SCRUB check %s free %zu MiB of %zu MiB%s, %d blocks of %d MiB = %zu MiB reserved and read without writing in %.1f s: "
           "words with the pattern %llu, not zero %llu, of %llu; ", v, free_mib, total_mib, waited, nblocks, SCRUB_BLOCK_MIB, mine, s,
           pattern, nz, (unsigned long long)mine * ((1 << 20) / 4));
    if (sure > 0) printf("at least %lld MiB of it the process before wrote (it wrote %zu MiB)\n", sure, written);
    else printf("nothing of it is certain to be what the process before wrote (%zu MiB): the two are not more than the card has\n", written);
    return sure <= 0 ? 3 : pattern || nz ? 1 : 0;
}

/* one child with its lines passed on; a fill's written MiB are read from its line. Its exit status, or -1 */
static int child(char *self, char *const av[], size_t *written)
{
    int fd[2], st = -1; pid_t pid = 0; posix_spawn_file_actions_t fa; char line[1024];
    if (pipe(fd)) return -1;
    posix_spawn_file_actions_init(&fa); posix_spawn_file_actions_adddup2(&fa, fd[1], 1); posix_spawn_file_actions_addclose(&fa, fd[0]);
    posix_spawn_file_actions_addclose(&fa, fd[1]);
    const int e = posix_spawn(&pid, self, &fa, NULL, av, environ);
    posix_spawn_file_actions_destroy(&fa); close(fd[1]);
    if (e) { close(fd[0]); return -1; }
    FILE *f = fdopen(fd[0], "r");
    while (f && fgets(line, sizeof line, f)) {
        const char *p = !strncmp(line, "CUDA_SCRUB fill", 15) ? strstr(line, " MiB = ") : NULL; size_t mib = 0;
        fputs(line, stdout);
        if (written && p && sscanf(p, " MiB = %zu MiB written", &mib) == 1) *written = mib;
    }
    if (f) fclose(f); else close(fd[0]);
    if (waitpid(pid, &st, 0) != pid || !WIFEXITED(st)) return -1;
    return WEXITSTATUS(st);
}

int main(int argc, char **argv)
{
    setvbuf(stdout, NULL, _IOLBF, 0);
    if (argc > 1 && !strcmp(argv[1], "fill")) return fill(argc > 2 && !strcmp(argv[2], "keep"));
    if (argc > 2 && !strcmp(argv[1], "check")) return check((size_t)strtoull(argv[2], NULL, 10));
    if (argc > 1) { printf("usage: %s [fill [keep] | check WRITTEN_MIB]\n", argv[0]); return 2; }
    int skipped = 0; char bad[96] = "";
    for (int keep = 0; keep < 2; keep++) {
        size_t written = 0; char w[24];
        char *fv[] = { argv[0], "fill", keep ? "keep" : NULL, NULL };
        int k = child(argv[0], fv, &written);
        if (k == 0) {
            snprintf(w, sizeof w, "%zu", written);
            char *cv[] = { argv[0], "check", w, NULL };
            k = child(argv[0], cv, NULL);
        }
        if (k == 3) skipped = 1;
        else if (k && !*bad) snprintf(bad, sizeof bad, "with the first process %s (status %d)", keep ? "leaving with its memory reserved" : "freeing its memory", k);
    }
    if (*bad) printf("CUDA_SCRUB FAIL %s\n", bad);
    else if (skipped) printf("CUDA_SCRUB SKIP nothing proven: see the lines above\n");
    else printf("CUDA_SCRUB PASS no word of a process's memory in the next one's, after one that freed it and after one that left with it reserved\n");
    return *bad ? 1 : skipped ? 3 : 0;
}
