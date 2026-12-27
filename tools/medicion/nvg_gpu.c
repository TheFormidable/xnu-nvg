/* SPDX-License-Identifier: GPL-3.0-only
 * nvg-gpu: what NVIDIA's own NVML (libnvidia-ml 620.70.06 behind our trampolines) says about the card, read only.
 * Sensors (temperature, power and its limit, clocks and their maximum, P-state, clock event reasons, fan), use (GPU,
 * memory, encoder, decoder), PCIe link and traffic, VRAM and BAR1, and the processes NVML lists with their VRAM.
 * The driver answers everything; a query it does not answer prints "-". Sets nothing.
 *   nvg-gpu            one report
 *   nvg-gpu -l N       every N seconds, one line each (for logs: fps.sh and vram_ia.sh use it)
 *   nvg-gpu -j         one JSON line */
#include <libproc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

typedef void *dev_t_;
int nvmlInit_v2(void); int nvmlShutdown(void); const char *nvmlErrorString(int);
int nvmlSystemGetDriverVersion(char *, unsigned);
int nvmlDeviceGetHandleByIndex_v2(unsigned, dev_t_ *); int nvmlDeviceGetName(dev_t_, char *, unsigned);
struct nvg_mem { unsigned long long total, free, used; };
int nvmlDeviceGetMemoryInfo(dev_t_, struct nvg_mem *); int nvmlDeviceGetBAR1MemoryInfo(dev_t_, struct nvg_mem *);
int nvmlDeviceGetTemperature(dev_t_, int, unsigned *); int nvmlDeviceGetPowerUsage(dev_t_, unsigned *);
int nvmlDeviceGetEnforcedPowerLimit(dev_t_, unsigned *); int nvmlDeviceGetFanSpeed(dev_t_, unsigned *);
int nvmlDeviceGetClockInfo(dev_t_, int, unsigned *); int nvmlDeviceGetMaxClockInfo(dev_t_, int, unsigned *);
int nvmlDeviceGetPerformanceState(dev_t_, int *); int nvmlDeviceGetCurrentClocksThrottleReasons(dev_t_, unsigned long long *);
struct nvg_util { unsigned gpu, memory; }; int nvmlDeviceGetUtilizationRates(dev_t_, struct nvg_util *);
int nvmlDeviceGetEncoderUtilization(dev_t_, unsigned *, unsigned *); int nvmlDeviceGetDecoderUtilization(dev_t_, unsigned *, unsigned *);
int nvmlDeviceGetCurrPcieLinkGeneration(dev_t_, unsigned *); int nvmlDeviceGetCurrPcieLinkWidth(dev_t_, unsigned *);
int nvmlDeviceGetMaxPcieLinkGeneration(dev_t_, unsigned *); int nvmlDeviceGetMaxPcieLinkWidth(dev_t_, unsigned *);
int nvmlDeviceGetPcieThroughput(dev_t_, int, unsigned *);
struct nvg_proc { unsigned pid; unsigned long long used; unsigned gi, ci; };
int nvmlDeviceGetComputeRunningProcesses_v3(dev_t_, unsigned *, struct nvg_proc *);
int nvmlDeviceGetGraphicsRunningProcesses_v3(dev_t_, unsigned *, struct nvg_proc *);

#define NA 0xffffffffu
struct snap {
    unsigned temp, mw, mw_lim, fan, gr, sm, mem, gr_max, mem_max, gen, width, gen_max, width_max, tx, rx, enc, dec, period;
    int pstate; unsigned long long reasons; struct nvg_util u; struct nvg_mem vram, bar1; int have_u, have_r;
};
static unsigned q1(int rc, unsigned v) { return rc ? NA : v; }
static void take(dev_t_ d, struct snap *s)
{
    unsigned v = 0;
    memset(s, 0, sizeof *s);
    s->temp = q1(nvmlDeviceGetTemperature(d, 0, &v), v);
    s->mw = q1(nvmlDeviceGetPowerUsage(d, &v), v);        s->mw_lim = q1(nvmlDeviceGetEnforcedPowerLimit(d, &v), v);
    s->fan = q1(nvmlDeviceGetFanSpeed(d, &v), v);
    s->gr = q1(nvmlDeviceGetClockInfo(d, 0, &v), v);      s->sm = q1(nvmlDeviceGetClockInfo(d, 1, &v), v);
    s->mem = q1(nvmlDeviceGetClockInfo(d, 2, &v), v);
    s->gr_max = q1(nvmlDeviceGetMaxClockInfo(d, 0, &v), v); s->mem_max = q1(nvmlDeviceGetMaxClockInfo(d, 2, &v), v);
    s->gen = q1(nvmlDeviceGetCurrPcieLinkGeneration(d, &v), v); s->width = q1(nvmlDeviceGetCurrPcieLinkWidth(d, &v), v);
    s->gen_max = q1(nvmlDeviceGetMaxPcieLinkGeneration(d, &v), v); s->width_max = q1(nvmlDeviceGetMaxPcieLinkWidth(d, &v), v);
    s->tx = q1(nvmlDeviceGetPcieThroughput(d, 0, &v), v); s->rx = q1(nvmlDeviceGetPcieThroughput(d, 1, &v), v);
    s->enc = q1(nvmlDeviceGetEncoderUtilization(d, &v, &s->period), v); s->dec = q1(nvmlDeviceGetDecoderUtilization(d, &v, &s->period), v);
    if (nvmlDeviceGetPerformanceState(d, &s->pstate)) s->pstate = -1;
    s->have_r = !nvmlDeviceGetCurrentClocksThrottleReasons(d, &s->reasons);
    s->have_u = !nvmlDeviceGetUtilizationRates(d, &s->u);
    if (nvmlDeviceGetMemoryInfo(d, &s->vram)) s->vram.total = 0;
    if (nvmlDeviceGetBAR1MemoryInfo(d, &s->bar1)) s->bar1.total = 0;
}
static const char *n(unsigned v, char *b) { if (v == NA) return "-"; snprintf(b, 16, "%u", v); return b; }
/* NVML's clock event reason bits (nvml.h) */
static void reasons(unsigned long long r, char *out, size_t len)
{
    static const struct { unsigned long long bit; const char *name; } t[] = {
        { 0x1, "idle" }, { 0x2, "app-clocks" }, { 0x4, "power-cap" }, { 0x8, "hw-slowdown" }, { 0x10, "sync-boost" },
        { 0x20, "sw-thermal" }, { 0x40, "hw-thermal" }, { 0x80, "hw-power-brake" }, { 0x100, "display-clocks" } };
    out[0] = 0;
    for (size_t i = 0; i < sizeof t / sizeof *t; i++)
        if (r & t[i].bit) { strlcat(out, out[0] ? "," : "", len); strlcat(out, t[i].name, len); }
    unsigned long long known = 0;
    for (size_t i = 0; i < sizeof t / sizeof *t; i++) known |= t[i].bit;
    if (r & ~known) { char x[32]; snprintf(x, sizeof x, "%sother(0x%llx)", out[0] ? "," : "", r & ~known); strlcat(out, x, len); }
    if (!out[0]) strlcpy(out, "none", len);
}
static void procs(dev_t_ d)
{
    struct nvg_proc p[128]; unsigned c;
    const char *kind[2] = { "compute", "graphics" };
    for (int k = 0; k < 2; k++) {
        c = 128;
        int rc = k ? nvmlDeviceGetGraphicsRunningProcesses_v3(d, &c, p) : nvmlDeviceGetComputeRunningProcesses_v3(d, &c, p);
        if (rc) { printf("  procesos %-8s : - (NVML %d: %s)\n", kind[k], rc, nvmlErrorString(rc)); continue; }
        printf("  procesos %-8s : %u\n", kind[k], c);
        for (unsigned i = 0; i < c; i++) {
            char name[64] = "?";
            proc_name((int)p[i].pid, name, sizeof name);
            if (p[i].used == ~0ull) printf("    %6u %-28s VRAM -\n", p[i].pid, name);
            else printf("    %6u %-28s VRAM %llu MiB\n", p[i].pid, name, p[i].used >> 20);
        }
    }
}
int main(int argc, char **argv)
{
    int every = 0, json = 0;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "-l") && i + 1 < argc) every = atoi(argv[++i]);
        else if (!strcmp(argv[i], "-j")) json = 1;
        else { fprintf(stderr, "uso: nvg-gpu [-l segundos] [-j]\n"); return 2; }
    }
    setvbuf(stdout, NULL, _IOLBF, 0);
    int rc = nvmlInit_v2();
    if (rc) { fprintf(stderr, "nvg-gpu: NVML no arranca: %d (%s)\n", rc, nvmlErrorString(rc)); return 3; }
    dev_t_ d = NULL; char name[96] = "", drv[32] = "", a[16], b[16], c[16], e[16], why[128], f[16], g[16], h[16], k[16];
    if ((rc = nvmlDeviceGetHandleByIndex_v2(0, &d))) { fprintf(stderr, "nvg-gpu: sin GPU 0: %s\n", nvmlErrorString(rc)); return 3; }
    nvmlDeviceGetName(d, name, sizeof name); nvmlSystemGetDriverVersion(drv, sizeof drv);
    struct snap s;
    if (every > 0) {
        printf("# hora temp_C W W_lim gr_MHz mem_MHz P gpu%% mem%% enc%% dec%% vram_used_MiB vram_free_MiB pcie_tx_KBs pcie_rx_KBs motivos ventilador%%\n");
        for (;;) {
            take(d, &s); reasons(s.reasons, why, sizeof why);
            char t[16]; time_t now = time(NULL); strftime(t, sizeof t, "%H:%M:%S", localtime(&now));
            char fv[16];   /* the fan last: fps.sh and vram_ia.sh read by column number */
            printf("%s %s %.1f %.1f %s %s %d %d %d %s %s %llu %llu %s %s %s %s\n", t, n(s.temp, a), s.mw == NA ? -1 : s.mw / 1000.0,
                   s.mw_lim == NA ? -1 : s.mw_lim / 1000.0, n(s.gr, b), n(s.mem, c), s.pstate, s.have_u ? (int)s.u.gpu : -1,
                   s.have_u ? (int)s.u.memory : -1, n(s.enc, e), n(s.dec, f), s.vram.used >> 20, s.vram.free >> 20,
                   n(s.tx, h), n(s.rx, k), s.have_r ? why : "-", n(s.fan, fv));
            sleep((unsigned)every);
        }
    }
    take(d, &s); reasons(s.reasons, why, sizeof why);
    if (json) {
        printf("{\"name\":\"%s\",\"driver\":\"%s\",\"temp_c\":%d,\"power_mw\":%d,\"power_limit_mw\":%d,\"fan_pct\":%d,"
               "\"clock_gr_mhz\":%d,\"clock_sm_mhz\":%d,\"clock_mem_mhz\":%d,\"pstate\":%d,\"util_gpu\":%d,\"util_mem\":%d,"
               "\"util_enc\":%d,\"util_dec\":%d,\"vram_total\":%llu,\"vram_used\":%llu,\"vram_free\":%llu,\"bar1_total\":%llu,"
               "\"bar1_used\":%llu,\"pcie_gen\":%d,\"pcie_width\":%d,\"reasons\":\"%s\"}\n",
               name, drv, (int)s.temp, (int)s.mw, (int)s.mw_lim, (int)s.fan, (int)s.gr, (int)s.sm, (int)s.mem, s.pstate,
               s.have_u ? (int)s.u.gpu : -1, s.have_u ? (int)s.u.memory : -1, (int)s.enc, (int)s.dec, s.vram.total, s.vram.used,
               s.vram.free, s.bar1.total, s.bar1.used, (int)s.gen, (int)s.width, s.have_r ? why : "-");
        return nvmlShutdown() != 0;
    }
    printf("%s, driver %s (NVML de NVIDIA)\n", name, drv);
    printf("  temperatura      : %s C   ventilador %s %%\n", n(s.temp, a), n(s.fan, b));
    printf("  potencia         : %.1f W de %.1f W\n", s.mw == NA ? -1 : s.mw / 1000.0, s.mw_lim == NA ? -1 : s.mw_lim / 1000.0);
    printf("  relojes          : gráfico %s MHz (máx %s), SM %s, memoria %s MHz (máx %s)\n", n(s.gr, a), n(s.gr_max, b), n(s.sm, c), n(s.mem, e), n(s.mem_max, f));
    printf("  P-state          : P%d   motivos de reloj: %s\n", s.pstate, s.have_r ? why : "-");
    if (s.have_u) printf("  uso              : GPU %u %%, memoria %u %%, codificador %s %%, decodificador %s %%\n", s.u.gpu, s.u.memory, n(s.enc, a), n(s.dec, b));
    printf("  PCIe             : Gen %s x%s (máx Gen %s x%s), TX %s KB/s, RX %s KB/s\n", n(s.gen, a), n(s.width, b), n(s.gen_max, c), n(s.width_max, e),
           n(s.tx, f), n(s.rx, g));
    printf("  VRAM             : %llu MiB, usada %llu, libre %llu\n", s.vram.total >> 20, s.vram.used >> 20, s.vram.free >> 20);
    if (s.bar1.total) printf("  BAR1             : %llu MiB, usada %llu\n", s.bar1.total >> 20, s.bar1.used >> 20);
    procs(d);
    return nvmlShutdown() != 0;
}
