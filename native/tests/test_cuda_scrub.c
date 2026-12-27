/* Stand-in CUDA driver for native/cuda/cuda_dylib_scrub.c (native/tests/test_cuda_scrub.sh links the two): a card of
 * 100 MiB whose memory and whose owners are a file (NVG_SCRUB_CARD), so that both outlive each process, as a card's
 * do. A block is 1 MiB (the program is built with SCRUB_BLOCK_MIB=1). What the stand-in does with memory that
 * changes hands is NVG_SCRUB_FAKE:
 *   scrub    zeroes memory when it is freed and when its owner dies
 *   none     never zeroes
 *   onfree   zeroes what is freed, not what a dead owner held
 *   dirty    as scrub, on a card whose never used memory is not zero
 *   refuse   as scrub; the second process is refused its 10th block
 *   nowrite  as scrub; cuMemsetD32 writes nothing
 *   slow     as scrub; a dead owner's memory comes back at the third cuMemGetInfo after its death
 *   never    as scrub; a dead owner's memory does not come back
 *   small    as scrub, with 40 MiB held by others instead of 20
 * Blocks are given from the top of the card in one process and from the bottom in the next: the two overlap as
 * little as the card's size lets them. */
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/types.h>
#include <unistd.h>

typedef unsigned long long dptr;
enum { TOTAL = 100, MIB = 1 << 20, OTHERS = -1, E_VALUE = 1, E_MEMORY = 2, E_NOT_INIT = 3, E_CONTEXT = 201 };
static const dptr BASE = 0x700000000ull;
struct card {
    int32_t owner[TOTAL];      /* 0 free, OTHERS, or the pid that holds the MiB */
    int32_t dead[TOTAL];       /* the MiB of an owner that died and whose memory has not come back yet */
    int32_t processes;         /* how many processes have called cuInit */
    int32_t infos;             /* cuMemGetInfo calls in this process */
    int32_t allocs;            /* cuMemAlloc calls in this process */
    uint32_t pad[4096 / 4 - 2 * TOTAL - 3];
    uint32_t mem[TOTAL][MIB / 4];
};
static struct card *card;
static int context, current;
static const char *mode(void) { const char *m = getenv("NVG_SCRUB_FAKE"); return m ? m : "scrub"; }
static int is(const char *m) { return !strcmp(mode(), m); }

static void give_back(int i, int zero) { if (zero) memset(card->mem[i], 0, MIB); card->owner[i] = 0; card->dead[i] = 0; }

int cuInit(unsigned flags)
{
    const char *path = getenv("NVG_SCRUB_CARD");
    if (flags || !path) return E_VALUE;
    if (card) return 0;
    const int fd = open(path, O_RDWR | O_CREAT, 0600);
    if (fd < 0) return E_VALUE;
    const off_t size = lseek(fd, 0, SEEK_END);
    if (size != (off_t)sizeof *card && ftruncate(fd, (off_t)sizeof *card)) { close(fd); return E_VALUE; }
    card = mmap(NULL, sizeof *card, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    close(fd);
    if (card == MAP_FAILED) { card = NULL; return E_VALUE; }
    if (size != (off_t)sizeof *card) {   /* a new card */
        for (int i = 0; i < (is("small") ? 40 : 20); i++) card->owner[i] = OTHERS;
        if (is("dirty")) for (int i = 0; i < TOTAL; i++) for (int w = 0; w < MIB / 4; w++) card->mem[i][w] = 0xa5a50000u + (unsigned)w;
    }
    card->processes++; card->infos = 0; card->allocs = 0;
    for (int i = 0; i < TOTAL; i++) {
        const int32_t p = card->owner[i];
        if (p <= 0 || !(kill(p, 0) == -1 && errno == ESRCH)) continue;   /* free, others', or alive */
        if (is("slow") || is("never")) card->dead[i] = 1;
        else give_back(i, !is("none") && !is("onfree"));
    }
    return 0;
}
int cuDeviceGet(int *dev, int ordinal) { if (!card) return E_NOT_INIT; if (ordinal) return E_VALUE; *dev = 0; return 0; }
int cuDevicePrimaryCtxRetain(void **ctx, int dev) { if (!card) return E_NOT_INIT; if (dev) return E_VALUE; context = 1; *ctx = &context; return 0; }
int cuDevicePrimaryCtxRelease_v2(int dev) { if (dev || !context) return E_VALUE; context = 0; return 0; }
int cuCtxSetCurrent(void *ctx) { if (ctx && (ctx != &context || !context)) return E_CONTEXT; current = ctx != NULL; return 0; }
int cuCtxSynchronize(void) { return current ? 0 : E_CONTEXT; }
int cuGetErrorName(int e, const char **name)
{
    *name = e == E_VALUE ? "CUDA_ERROR_INVALID_VALUE" : e == E_MEMORY ? "CUDA_ERROR_OUT_OF_MEMORY" : e == E_NOT_INIT ? "CUDA_ERROR_NOT_INITIALIZED" :
            e == E_CONTEXT ? "CUDA_ERROR_INVALID_CONTEXT" : "?";
    return 0;
}
int cuMemGetInfo_v2(size_t *fr, size_t *total)
{
    size_t n = 0;
    if (!current) return E_CONTEXT;
    if (++card->infos == 3 && is("slow")) for (int i = 0; i < TOTAL; i++) if (card->dead[i]) give_back(i, 1);
    for (int i = 0; i < TOTAL; i++) n += !card->owner[i];
    *fr = n * MIB; *total = (size_t)TOTAL * MIB;
    return 0;
}
int cuMemAlloc_v2(dptr *d, size_t bytes)
{
    if (!current) return E_CONTEXT;
    if (bytes != MIB) return E_VALUE;
    if (++card->allocs == 10 && card->processes == 2 && is("refuse")) return E_MEMORY;
    const int up = card->processes & 1;
    for (int k = 0; k < TOTAL; k++) {
        const int i = up ? k : TOTAL - 1 - k;
        if (!card->owner[i]) { card->owner[i] = (int32_t)getpid(); *d = BASE + (dptr)i * MIB; return 0; }
    }
    return E_MEMORY;
}
/* the MiB of an address this process holds, or -1 */
static int mine(dptr d, size_t bytes)
{
    if (!current || d < BASE || d >= BASE + (dptr)TOTAL * MIB) return -1;
    const int i = (int)((d - BASE) / MIB);
    if (card->owner[i] != (int32_t)getpid() || (d - BASE) % MIB + bytes > MIB) return -1;
    return i;
}
int cuMemFree_v2(dptr d)
{
    const int i = mine(d, 0);
    if (i < 0 || (d - BASE) % MIB) return E_VALUE;
    give_back(i, !is("none"));
    return 0;
}
int cuMemsetD32_v2(dptr d, unsigned value, size_t words)
{
    const int i = mine(d, words * 4);
    if (i < 0 || (d - BASE) % 4) return E_VALUE;
    if (!is("nowrite")) for (size_t w = 0; w < words; w++) card->mem[i][(d - BASE) % MIB / 4 + w] = value;
    return 0;
}
int cuMemcpyDtoH_v2(void *host, dptr d, size_t bytes)
{
    const int i = mine(d, bytes);
    if (i < 0) return E_VALUE;
    memcpy(host, (const char *)card->mem[i] + (d - BASE) % MIB, bytes);
    return 0;
}
