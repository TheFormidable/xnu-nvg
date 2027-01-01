/* SPDX-License-Identifier: GPL-3.0-only
 *
 * K1 alloc probe: what one RM call costs from a native process, under NVGRM
 * (2508c38b:docs/historico/diseno/K1-primer-arranque.md). K1 boot 12: through the Vulkan ICD a vkAllocateMemory took ~3.5 ms and a
 * vkFreeMemory ~1 ms (NGX probe, NVG_NGX_PROFILE). This times the RM's own share, without the ICD or the runtime:
 *
 *   k1alloc RUN_DIR [--count N] [--only KIND]   (default 20, at most 200; RUN_DIR is created if missing; KIND: one of
 *                                                the tags below, such as sys2m)
 *
 * Steps, each call timed on its own, one line per step (microseconds):
 *   STEP name n=<calls> ok=<n> min_us= p50_us= p90_us= max_us= sleeps=<per call> [status=0x<first RM error>]
 *     (sleeps: times the process gave up the processor, whatever it waited for)
 *   - ctrl_cpu: NV0080_CTRL_CMD_GPU_GET_NUM_SUBDEVICES, answered by the CPU-side RM (the ioctl's own cost);
 *   - ctrl_gsp: NV2080_CTRL_CMD_PERF_GET_CURRENT_PSTATE, routed to the GSP (one RPC round trip);
 *   - vid_alloc_<size>/vid_free_<size>: RM_ALLOC/RM_FREE of NV01_MEMORY_LOCAL_USER (VRAM; the device-local shape the
 *     ICD uses: IMAGE, flags 0x400d, 64 KiB pages) for 64 KiB, 4 MiB and 16 MiB;
 *   - sys_alloc_<size>/sys_free_<size>: the same with NV01_MEMORY_SYSTEM (system memory the GPU reaches over PCIe,
 *     cached, non-contiguous; what a host-visible Vulkan buffer is) for 64 KiB, 4 MiB and 16 MiB;
 *   - syswc_* and sysuc_*: the same system memory write-combined and uncached (K1 boot 13: the cost per MiB of a
 *     system-memory allocation depends on how the layer allocates, zeroes and sets the cache mode of its pages);
 *   - sys2m_*: cached system memory in 2 MiB pages, each physically contiguous, 4 and 16 MiB; 16 MiB is what nvidia-uvm
 *     asks for its push buffer every time a card is registered. XNU has no lists of free memory by size: it walks the
 *     pages of the machine for each one (2027-01-01);
 *   - sysc_64k: 64 KiB in one physically contiguous piece.
 * Each allocation is freed before the next, so at most 16 MiB is held at a time; the client is freed at the end.
 * Nothing is mapped and nothing runs on the GPU. Runs as the logged-in user (never root): in the K1 boot over
 * xnvg-v1 (NVGRM), and refuses to run when that service is absent. */
#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <sys/resource.h>
#include <sys/stat.h>

#include "nvtypes.h"
#include "nvos.h"
#include "nvlimits.h"
#include "nvmisc.h"
#include "class/cl0080.h"
#include "class/cl2080.h"
#include "class/cl003e.h"
#include "class/cl0040.h"
#include "ctrl/ctrl0080/ctrl0080gpu.h"
#include "ctrl/ctrl2080/ctrl2080perf.h"
#include "nv-ioctl.h"
#include "nv_escape.h"
#include "nv-unix-nvos-params-wrappers.h"
#include "rmt_abi.h"
#define K1RM_HANDLE_BASE 0xcaf20001u
#include "k1rm.h"

#define MAX_COUNT 200

#ifdef __APPLE__
static int journal = -1;

static uint64_t now_us(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000u + (uint64_t)ts.tv_nsec / 1000u;
}
static void logf_(const char *fmt, ...) {
    char line[512];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(line, sizeof line, fmt, ap);
    va_end(ap);
    if (n < 0) return;
    if ((size_t)n >= sizeof line) n = sizeof line - 1;
    fputs(line, stdout);
    fflush(stdout);
    if (journal >= 0) (void)!write(journal, line, (size_t)n);
}
#define LOG(...) logf_(__VA_ARGS__)
static int rm_ctrl(uintptr_t c, NvHandle client, NvHandle obj, NvU32 cmd, void *params, NvU32 size) {
    NvU32 st;
    int rc = rm_ctrl_status(c, client, obj, cmd, params, size, &st);
    return rc ? rc : (st ? -(int)st : 0);
}


/* One step's timings */
struct step { const char *name; unsigned n, ok; int first_err; uint64_t us[MAX_COUNT], sleeps; };
static int cmp_u64(const void *a, const void *b) {
    uint64_t x = *(const uint64_t *)a, y = *(const uint64_t *)b;
    return x < y ? -1 : x > y;
}
static uint64_t sleeps(void) {
    struct rusage u;
    return getrusage(RUSAGE_SELF, &u) ? 0 : (uint64_t)u.ru_nvcsw + (uint64_t)u.ru_nivcsw;
}
static void step_add(struct step *s, uint64_t us, int rc) {
    if (s->n < MAX_COUNT) s->us[s->n] = us;
    s->n++;
    if (!rc) s->ok++;
    else if (!s->first_err) s->first_err = rc;
}
static void step_print(struct step *s) {
    unsigned n = s->n < MAX_COUNT ? s->n : MAX_COUNT;
    char err[48] = "";
    if (s->first_err < 0) snprintf(err, sizeof err, " status=0x%x", (unsigned)-s->first_err);
    else if (s->first_err > 0) snprintf(err, sizeof err, " errno=%d", s->first_err);
    if (!n) { LOG("STEP %s n=0%s\n", s->name, err); return; }
    qsort(s->us, n, sizeof s->us[0], cmp_u64);
    LOG("STEP %s n=%u ok=%u min_us=%llu p50_us=%llu p90_us=%llu max_us=%llu sleeps=%llu%s\n", s->name, s->n, s->ok,
        (unsigned long long)s->us[0], (unsigned long long)s->us[n / 2], (unsigned long long)s->us[(n * 9) / 10],
        (unsigned long long)s->us[n - 1], (unsigned long long)(s->sleeps / s->n), err);
}

/* NV_MEMORY_ALLOCATION_PARAMS for one allocation of `size` bytes: VRAM in the ICD's device-local shape, or system
 * memory (cached, non-contiguous) */
enum { KIND_VID, KIND_SYS, KIND_SYSWC, KIND_SYSUC, KIND_SYS2M, KIND_SYSC, KIND_N };
static const char *const kind_tag[KIND_N] = { "vid", "sys", "syswc", "sysuc", "sys2m", "sysc" };
static int shape_ok(int kind, NvU64 size) {
    return kind == KIND_SYS2M ? size >= (2u << 20) : kind == KIND_SYSC ? size <= (64u << 10) : 1;
}
static void mem_params(NV_MEMORY_ALLOCATION_PARAMS *m, NvHandle client, int kind, NvU64 size) {
    memset(m, 0, sizeof *m);
    m->owner = client;
    m->type = NVOS32_TYPE_IMAGE;
    m->size = size;
    if (kind == KIND_VID) {
        m->flags = NVOS32_ALLOC_FLAGS_IGNORE_BANK_PLACEMENT | NVOS32_ALLOC_FLAGS_FORCE_MEM_GROWS_DOWN |
                   NVOS32_ALLOC_FLAGS_FORCE_ALIGN_HOST_PAGE | NVOS32_ALLOC_FLAGS_MEMORY_HANDLE_PROVIDED;
        m->attr = DRF_DEF(OS32, _ATTR, _LOCATION, _VIDMEM) | DRF_DEF(OS32, _ATTR, _PAGE_SIZE, _BIG);
    } else {
        m->flags = NVOS32_ALLOC_FLAGS_FORCE_ALIGN_HOST_PAGE | NVOS32_ALLOC_FLAGS_MEMORY_HANDLE_PROVIDED;
        m->attr = DRF_DEF(OS32, _ATTR, _LOCATION, _PCI) |
                  (kind == KIND_SYSC ? DRF_DEF(OS32, _ATTR, _PHYSICALITY, _CONTIGUOUS)
                                     : DRF_DEF(OS32, _ATTR, _PHYSICALITY, _NONCONTIGUOUS)) |
                  (kind == KIND_SYS2M ? DRF_DEF(OS32, _ATTR, _PAGE_SIZE, _HUGE) : DRF_DEF(OS32, _ATTR, _PAGE_SIZE, _4KB)) |
                  (kind == KIND_SYSWC ? DRF_DEF(OS32, _ATTR, _COHERENCY, _WRITE_COMBINE)
                   : kind == KIND_SYSUC ? DRF_DEF(OS32, _ATTR, _COHERENCY, _UNCACHED)
                                        : DRF_DEF(OS32, _ATTR, _COHERENCY, _CACHED));
        if (kind == KIND_SYS2M) m->attr2 = DRF_DEF(OS32, _ATTR2, _PAGE_SIZE_HUGE, _2MB);
    }
}

int main(int argc, char **argv) {
    const char *dir = NULL, *only = NULL;
    long count = 20;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--count") && i + 1 < argc) count = strtol(argv[++i], NULL, 10);
        else if (!strcmp(argv[i], "--only") && i + 1 < argc) only = argv[++i];
        else if (!dir) dir = argv[i];
        else count = -1;
    }
    int known = !only;
    for (int k = 0; only && k < KIND_N; k++) known |= !strcmp(only, kind_tag[k]);
    if (!dir || count < 1 || count > MAX_COUNT || !known) {
        fprintf(stderr, "usage: k1alloc RUN_DIR [--count 1..%d] [--only vid|sys|syswc|sysuc|sys2m|sysc]\n", MAX_COUNT);
        return 2;
    }
    if (geteuid() == 0) { fprintf(stderr, "k1alloc: not as root\n"); return 2; }
    char path[1024];
    snprintf(path, sizeof path, "%s/alloc.log", dir);
    if (mkdir(dir, 0755) && errno != EEXIST) { fprintf(stderr, "k1alloc: %s: %s\n", dir, strerror(errno)); return 2; }
    journal = open(path, O_WRONLY | O_CREAT | O_EXCL, 0644);
    if (journal < 0) { fprintf(stderr, "k1alloc: %s: %s (use a new RUN_DIR)\n", path, strerror(errno)); return 2; }
    if (!rmt_xnvg_present()) { LOG("STOP: no XnuNvgRM service; this probe only runs on independent K1\n"); return 3; }
    A = &rmt_xnvg_v1;
    LOG("K1 alloc pid %d count %ld adapter %s\n", (int)getpid(), count, A->name);

    int rc, failed = 0;
    uintptr_t ctl = 0, gpu = 0;
    NvHandle client = 0, dev = 0, sub = 0;
    rc = A->open(&F, 0, &ctl);
    if (!rc) rc = A->open(&F, 1, &gpu);
    uint32_t ctl_index = 0;
    if (!rc) rc = A->client_index(&F, ctl, &ctl_index);
    nv_ioctl_register_fd_t reg = { .ctl_fd = (int)ctl_index };
    if (!rc) rc = esc(gpu, NV_ESC_REGISTER_FD, &reg, sizeof reg);
    if (!rc) rc = rm_alloc(ctl, 0, 0, &client, NV01_ROOT_CLIENT_CLASS, NULL, 0);
    NV0080_ALLOC_PARAMETERS dp;
    memset(&dp, 0, sizeof dp);
    if (!rc) rc = rm_alloc(ctl, client, client, &dev, NV01_DEVICE_0, &dp, sizeof dp);
    NV2080_ALLOC_PARAMETERS sp = { .subDeviceId = 0 };
    if (!rc) rc = rm_alloc(ctl, client, dev, &sub, NV20_SUBDEVICE_0, &sp, sizeof sp);
    if (rc) { LOG("STOP: open or allocation failed: rc %d status 0x%x\n", rc, F.status); failed = 1; goto done; }
    LOG("client 0x%x device 0x%x subdevice 0x%x\n", client, dev, sub);

    static struct step s_cpu = { .name = "ctrl_cpu" }, s_gsp = { .name = "ctrl_gsp" };
    for (long i = 0; i < count; i++) {
        NV0080_CTRL_GPU_GET_NUM_SUBDEVICES_PARAMS ns = { 0 };
        uint64_t t = now_us();
        rc = rm_ctrl(ctl, client, dev, NV0080_CTRL_CMD_GPU_GET_NUM_SUBDEVICES, &ns, sizeof ns);
        step_add(&s_cpu, now_us() - t, rc);
        NV2080_CTRL_PERF_GET_CURRENT_PSTATE_PARAMS ps = { 0 };
        t = now_us();
        rc = rm_ctrl(ctl, client, sub, NV2080_CTRL_CMD_PERF_GET_CURRENT_PSTATE, &ps, sizeof ps);
        step_add(&s_gsp, now_us() - t, rc);
    }
    step_print(&s_cpu);
    step_print(&s_gsp);

    static const struct { const char *tag; NvU64 size; } sizes[] = {
        { "64k", 64u << 10 }, { "4m", 4u << 20 }, { "16m", 16u << 20 } };
    for (int kind = 0; kind < KIND_N; kind++)
        for (unsigned k = 0; k < sizeof sizes / sizeof sizes[0]; k++) {
            if (!shape_ok(kind, sizes[k].size) || (only && strcmp(only, kind_tag[kind]))) continue;
            const int vid = kind == KIND_VID;
            static struct step sa, sf;
            char na[32], nf[32];
            snprintf(na, sizeof na, "%s_alloc_%s", kind_tag[kind], sizes[k].tag);
            snprintf(nf, sizeof nf, "%s_free_%s", kind_tag[kind], sizes[k].tag);
            memset(&sa, 0, sizeof sa);
            memset(&sf, 0, sizeof sf);
            sa.name = na;
            sf.name = nf;
            for (long i = 0; i < count; i++) {
                NV_MEMORY_ALLOCATION_PARAMS m;
                mem_params(&m, client, kind, sizes[k].size);
                NvHandle mem = 0;
                uint64_t z = sleeps(), t = now_us();
                rc = rm_alloc(ctl, client, dev, &mem, vid ? NV01_MEMORY_LOCAL_USER : NV01_MEMORY_SYSTEM, &m, sizeof m);
                step_add(&sa, now_us() - t, rc);
                sa.sleeps += sleeps() - z;
                if (rc) break;   /* the same shape will not do better on the next call */
                z = sleeps();
                t = now_us();
                rc = rm_free(ctl, client, dev, mem);
                step_add(&sf, now_us() - t, rc);
                sf.sleeps += sleeps() - z;
                if (rc) break;
            }
            step_print(&sa);
            step_print(&sf);
            if (sa.ok < sa.n || sf.ok < sf.n) failed = 1;
        }
    if (s_cpu.ok < s_cpu.n || s_gsp.ok < s_gsp.n) failed = 1;

done:
    if (client) (void)rm_free(ctl, client, client, client);
    if (gpu) (void)A->close(&F, gpu);
    if (ctl) (void)A->close(&F, ctl);
    LOG("K1 ALLOC %s\n", failed ? "FAIL" : "DONE");
    close(journal);
    return failed ? 1 : 0;
}
#else
int main(void) { fprintf(stderr, "k1alloc runs on the Mac only\n"); return 2; }
#endif
