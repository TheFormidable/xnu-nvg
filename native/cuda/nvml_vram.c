/* nvml_vram: who holds the card's memory, as NVIDIA's NVML answers it through the RM (libnvidia-ml.dylib):
 * total / reserved (firmware, driver) / used / free, BAR1, and every process with memory on the card (graphics and
 * compute), largest first. Read only. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <libproc.h>
int nvmlInit_v2(void); int nvmlShutdown(void); const char *nvmlErrorString(int);
int nvmlDeviceGetHandleByIndex_v2(unsigned, void **);
struct mem { unsigned long long total, free, used; }; int nvmlDeviceGetMemoryInfo(void *, struct mem *);
struct mem2 { unsigned version; unsigned long long total, reserved, free, used; }; int nvmlDeviceGetMemoryInfo_v2(void *, struct mem2 *);
struct bar1 { unsigned long long total, free, used; }; int nvmlDeviceGetBAR1MemoryInfo(void *, struct bar1 *);
struct pinfo { unsigned pid; unsigned long long used; unsigned gi, ci; };
int nvmlDeviceGetGraphicsRunningProcesses_v3(void *, unsigned *, struct pinfo *);
int nvmlDeviceGetComputeRunningProcesses_v3(void *, unsigned *, struct pinfo *);
#define MiB(x) ((x) >> 20)
static int by_used(const void *a, const void *b)
{
    const struct pinfo *x = a, *y = b;
    return x->used < y->used ? 1 : x->used > y->used ? -1 : 0;
}
static void list(const char *what, int (*fn)(void *, unsigned *, struct pinfo *), void *dev)
{
    static struct pinfo p[512]; unsigned n = 512; unsigned long long sum = 0;
    int e = fn(dev, &n, p);
    if (e) { printf("%s: not answered: %d (%s)\n", what, e, nvmlErrorString(e)); return; }
    qsort(p, n, sizeof *p, by_used);
    for (unsigned i = 0; i < n; i++) sum += p[i].used == ~0ull ? 0 : p[i].used;
    printf("%s: %u processes, %llu MiB\n", what, n, MiB(sum));
    for (unsigned i = 0; i < n; i++) {
        char name[256] = "?";
        if (proc_name((int)p[i].pid, name, sizeof name) <= 0) { char path[PROC_PIDPATHINFO_MAXSIZE]; if (proc_pidpath((int)p[i].pid, path, sizeof path) > 0) snprintf(name, sizeof name, "%s", strrchr(path, '/') ? strrchr(path, '/') + 1 : path); }
        if (p[i].used == ~0ull) printf("  %6u %-32s   n/a\n", p[i].pid, name);
        else printf("  %6u %-32s %6llu MiB\n", p[i].pid, name, MiB(p[i].used));
    }
}
int main(void)
{
    void *dev = NULL; int e;
    setvbuf(stdout, NULL, _IOLBF, 0);
    if ((e = nvmlInit_v2()) || (e = nvmlDeviceGetHandleByIndex_v2(0, &dev))) { printf("NVML: %d (%s)\n", e, nvmlErrorString(e)); return 4; }
    struct mem2 m2 = { (unsigned)(sizeof(struct mem2) | (2u << 24)), 0, 0, 0, 0 };
    if (!(e = nvmlDeviceGetMemoryInfo_v2(dev, &m2)))
        printf("memory: total %llu MiB, reserved %llu, used %llu, free %llu\n", MiB(m2.total), MiB(m2.reserved), MiB(m2.used), MiB(m2.free));
    else {
        struct mem m = { 0, 0, 0 };
        printf("memory v2 not answered: %d (%s)\n", e, nvmlErrorString(e));
        if (!nvmlDeviceGetMemoryInfo(dev, &m)) printf("memory: total %llu MiB, used %llu, free %llu\n", MiB(m.total), MiB(m.used), MiB(m.free));
    }
    struct bar1 b = { 0, 0, 0 };
    if (!nvmlDeviceGetBAR1MemoryInfo(dev, &b)) printf("bar1: total %llu MiB, used %llu, free %llu\n", MiB(b.total), MiB(b.used), MiB(b.free));
    list("graphics", nvmlDeviceGetGraphicsRunningProcesses_v3, dev);
    list("compute", nvmlDeviceGetComputeRunningProcesses_v3, dev);
    nvmlShutdown();
    return 0;
}
