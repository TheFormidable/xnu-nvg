/* nvg-smi (audit E2): an nvidia-smi-style summary answered by NVIDIA's own NVML (libnvidia-ml.so.1 620.70.06
 * behind libnvidia-ml.dylib), as nvidia-smi does on Linux: the vendor library asks the RM. Nothing here computes a
 * value; a query NVML does not answer shows "-" and its error.
 *   nvg_smi          once
 *   nvg_smi -l N     every N seconds (Ctrl-C ends)
 *   nvg_smi -q       one line key=value, for scripts and tools/tanda */
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

int nvmlInit_v2(void); int nvmlShutdown(void); const char *nvmlErrorString(int);
int nvmlSystemGetDriverVersion(char *, unsigned); int nvmlSystemGetCudaDriverVersion_v2(int *);
int nvmlDeviceGetCount_v2(unsigned *); int nvmlDeviceGetHandleByIndex_v2(unsigned, void **);
int nvmlDeviceGetName(void *, char *, unsigned); int nvmlDeviceGetPciInfo_v3(void *, void *);
struct mem { unsigned long long total, free, used; }; int nvmlDeviceGetMemoryInfo(void *, struct mem *);
struct util { unsigned gpu, memory; }; int nvmlDeviceGetUtilizationRates(void *, struct util *);
int nvmlDeviceGetTemperature(void *, int, unsigned *); int nvmlDeviceGetFanSpeed(void *, unsigned *);
int nvmlDeviceGetPowerUsage(void *, unsigned *); int nvmlDeviceGetEnforcedPowerLimit(void *, unsigned *);
int nvmlDeviceGetPerformanceState(void *, int *);
int nvmlDeviceGetClockInfo(void *, int, unsigned *); int nvmlDeviceGetMaxClockInfo(void *, int, unsigned *);
int nvmlDeviceGetCurrPcieLinkGeneration(void *, unsigned *); int nvmlDeviceGetCurrPcieLinkWidth(void *, unsigned *);
int nvmlDeviceGetEncoderUtilization(void *, unsigned *, unsigned *);
int nvmlDeviceGetDecoderUtilization(void *, unsigned *, unsigned *);

enum { CLK_GRAPHICS = 0, CLK_SM = 1, CLK_MEM = 2, TEMP_GPU = 0 };

struct sample {
    int ok_t, ok_fan, ok_w, ok_lim, ok_p, ok_gr, ok_mem, ok_grmax, ok_memmax, ok_util, ok_gen, ok_wid, ok_enc, ok_dec;
    unsigned t, fan, mw, lim, gr, memclk, grmax, memmax, gen, wid, enc, dec, period;
    int pstate;
    struct util u;
    struct mem m;
};

static void take(void *dev, struct sample *s)
{
    memset(s, 0, sizeof *s);
    s->ok_t = !nvmlDeviceGetTemperature(dev, TEMP_GPU, &s->t);
    s->ok_fan = !nvmlDeviceGetFanSpeed(dev, &s->fan);
    s->ok_w = !nvmlDeviceGetPowerUsage(dev, &s->mw);
    s->ok_lim = !nvmlDeviceGetEnforcedPowerLimit(dev, &s->lim);
    s->ok_p = !nvmlDeviceGetPerformanceState(dev, &s->pstate);
    s->ok_gr = !nvmlDeviceGetClockInfo(dev, CLK_GRAPHICS, &s->gr);
    s->ok_mem = !nvmlDeviceGetClockInfo(dev, CLK_MEM, &s->memclk);
    s->ok_grmax = !nvmlDeviceGetMaxClockInfo(dev, CLK_GRAPHICS, &s->grmax);
    s->ok_memmax = !nvmlDeviceGetMaxClockInfo(dev, CLK_MEM, &s->memmax);
    s->ok_util = !nvmlDeviceGetUtilizationRates(dev, &s->u);
    s->ok_gen = !nvmlDeviceGetCurrPcieLinkGeneration(dev, &s->gen);
    s->ok_wid = !nvmlDeviceGetCurrPcieLinkWidth(dev, &s->wid);
    s->ok_enc = !nvmlDeviceGetEncoderUtilization(dev, &s->enc, &s->period);
    s->ok_dec = !nvmlDeviceGetDecoderUtilization(dev, &s->dec, &s->period);
    (void)nvmlDeviceGetMemoryInfo(dev, &s->m);
}

/* "%u<unit>" or "-" */
static const char *fmt(char *b, size_t n, int ok, unsigned v, const char *unit)
{
    if (ok) snprintf(b, n, "%u%s", v, unit); else snprintf(b, n, "-");
    return b;
}

static void table(const char *name, const char *drv, int cuda, const char *bus, const struct sample *s)
{
    char t[16], fan[16], p[16], w[24], gr[24], mc[24], ut[16], mu[16], pci[24], enc[16], dec[16];
    time_t now = time(NULL);
    char when[32];
    strftime(when, sizeof when, "%Y-%m-%d %H:%M:%S", localtime(&now));
    if (s->ok_w && s->ok_lim) snprintf(w, sizeof w, "%.1fW / %uW", s->mw / 1000.0, s->lim / 1000);
    else if (s->ok_w) snprintf(w, sizeof w, "%.1fW", s->mw / 1000.0);
    else snprintf(w, sizeof w, "-");
    if (s->ok_p) snprintf(p, sizeof p, "P%d", s->pstate); else snprintf(p, sizeof p, "-");
    if (s->ok_gr) snprintf(gr, sizeof gr, "%u/%u MHz", s->gr, s->ok_grmax ? s->grmax : 0); else snprintf(gr, sizeof gr, "-");
    if (s->ok_mem) snprintf(mc, sizeof mc, "%u/%u MHz", s->memclk, s->ok_memmax ? s->memmax : 0); else snprintf(mc, sizeof mc, "-");
    if (s->ok_gen && s->ok_wid) snprintf(pci, sizeof pci, "Gen%u x%u", s->gen, s->wid); else snprintf(pci, sizeof pci, "-");
    printf("+-----------------------------------------------------------------------------+\n");
    printf("| nvg-smi %-19s Driver %-12s CUDA %d.%-3d (NVIDIA NVML) |\n", when, drv, cuda / 1000, (cuda % 1000) / 10);
    printf("+-----------------------------------------------------------------------------+\n");
    printf("| %-28s Bus %-16s PCIe %-22s|\n", name, bus, pci);
    printf("| Fan %-5s Temp %-5s Perf %-4s Power %-17s Graphics %-14s |\n", fmt(fan, sizeof fan, s->ok_fan, s->fan, "%"),
           fmt(t, sizeof t, s->ok_t, s->t, "C"), p, w, gr);
    printf("| Memory %6llu / %-6llu MiB   Mem clock %-16s Util %-5s Mem %-5s |\n", s->m.used >> 20, s->m.total >> 20, mc,
           fmt(ut, sizeof ut, s->ok_util, s->u.gpu, "%"), fmt(mu, sizeof mu, s->ok_util, s->u.memory, "%"));
    printf("| Encoder %-5s Decoder %-5s %46s|\n", fmt(enc, sizeof enc, s->ok_enc, s->enc, "%"), fmt(dec, sizeof dec, s->ok_dec, s->dec, "%"), "");
    printf("+-----------------------------------------------------------------------------+\n");
}

static void line(const char *name, const char *drv, const struct sample *s)
{
    printf("NVG_SMI name=\"%s\" driver=%s", name, drv);
#define KV(ok, key, v) do { if (ok) printf(" " key "=%u", (unsigned)(v)); else printf(" " key "=-"); } while (0)
    KV(s->ok_t, "temp_c", s->t); KV(s->ok_fan, "fan_pct", s->fan); KV(s->ok_w, "power_mw", s->mw);
    KV(s->ok_lim, "power_limit_mw", s->lim); KV(s->ok_p, "pstate", s->pstate); KV(s->ok_gr, "gr_mhz", s->gr);
    KV(s->ok_mem, "mem_mhz", s->memclk); KV(s->ok_util, "util_gpu", s->u.gpu); KV(s->ok_util, "util_mem", s->u.memory);
    KV(s->ok_gen, "pcie_gen", s->gen); KV(s->ok_wid, "pcie_width", s->wid); KV(s->ok_enc, "enc_pct", s->enc);
    KV(s->ok_dec, "dec_pct", s->dec);
#undef KV
    printf(" mem_used_mib=%llu mem_total_mib=%llu\n", s->m.used >> 20, s->m.total >> 20);
}

static volatile sig_atomic_t stop;
static void on_int(int sig) { (void)sig; stop = 1; }

int main(int argc, char **argv)
{
    int interval = 0, quiet = 0;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "-l") && i + 1 < argc) interval = atoi(argv[++i]);
        else if (!strcmp(argv[i], "-q")) quiet = 1;
        else { fprintf(stderr, "usage: nvg_smi [-l SECONDS] [-q]\n"); return 2; }
    }
    setvbuf(stdout, NULL, _IOLBF, 0);
    int e = nvmlInit_v2();
    if (e) { printf("nvg-smi: nvmlInit = %d (%s)\n", e, nvmlErrorString(e)); return 4; }
    char drv[80] = "", name[96] = "", bus[32] = "-";
    unsigned n = 0;
    int cuda = 0;
    void *dev = NULL;
    (void)nvmlSystemGetDriverVersion(drv, sizeof drv);
    (void)nvmlSystemGetCudaDriverVersion_v2(&cuda);
    e = nvmlDeviceGetCount_v2(&n);
    if (e || !n || (e = nvmlDeviceGetHandleByIndex_v2(0, &dev))) {
        printf("nvg-smi: no GPU from NVML (count %u, %d %s)\n", n, e, nvmlErrorString(e));
        nvmlShutdown();
        return 4;
    }
    (void)nvmlDeviceGetName(dev, name, sizeof name);
    unsigned char pci[128];
    memset(pci, 0, sizeof pci);
    if (!nvmlDeviceGetPciInfo_v3(dev, pci)) snprintf(bus, sizeof bus, "%.16s", (const char *)pci); /* busIdLegacy */
    signal(SIGINT, on_int);
    signal(SIGTERM, on_int);
    do {
        struct sample s;
        take(dev, &s);
        if (interval > 0 && !quiet) printf("\033[H\033[2J");
        if (quiet) line(name, drv, &s); else table(name, drv, cuda, bus, &s);
        for (int k = 0; interval > 0 && k < interval && !stop; k++) sleep(1);
    } while (interval > 0 && !stop);
    nvmlShutdown();
    return 0;
}
