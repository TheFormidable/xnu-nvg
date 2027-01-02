/* SPDX-License-Identifier: GPL-3.0-only */
/* nvidia-smi for macOS: NVIDIA's NVML answers and this prints it, with the options, names, layout and exit codes of NVIDIA's
 * own program (which is a Linux one), for what other programs ask of it: the table, -L, --query-gpu, --query-compute-apps,
 * -q, dmon and --version. It only reads: what changes the card is refused. A value the driver does not give is [N/A]. */
#define _DEFAULT_SOURCE
#define _DARWIN_C_SOURCE
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>
#ifdef __APPLE__
#include <libproc.h>
#endif
typedef void *dev;
struct pci { char old[16]; unsigned domain, bus, device, id, sub; char bus_id[32]; };
struct mem1 { unsigned long long total, free, used; };
struct mem2 { unsigned version; unsigned long long total, reserved, free, used; };
struct util { unsigned gpu, memory; };
struct sample { unsigned id, scope; long long when, took; int type, rc; union { double d; unsigned u; unsigned long long ull; } v; };
struct proc { unsigned pid; unsigned long long used; unsigned gi, ci; };
int nvmlInit_v2(void); int nvmlShutdown(void); const char *nvmlErrorString(int);
int nvmlSystemGetDriverVersion(char *, unsigned); int nvmlSystemGetNVMLVersion(char *, unsigned); int nvmlSystemGetCudaDriverVersion_v2(int *);
int nvmlSystemGetProcessName(unsigned, char *, unsigned); int nvmlDeviceGetCount_v2(unsigned *); int nvmlDeviceGetHandleByIndex_v2(unsigned, dev *);
int nvmlDeviceGetName(dev, char *, unsigned); int nvmlDeviceGetUUID(dev, char *, unsigned); int nvmlDeviceGetSerial(dev, char *, unsigned);
int nvmlDeviceGetVbiosVersion(dev, char *, unsigned); int nvmlDeviceGetPciInfo_v3(dev, struct pci *);
int nvmlDeviceGetMemoryInfo(dev, struct mem1 *); int nvmlDeviceGetMemoryInfo_v2(dev, struct mem2 *);
int nvmlDeviceGetTemperature(dev, int, unsigned *); int nvmlDeviceGetUtilizationRates(dev, struct util *);
int nvmlDeviceGetEncoderUtilization(dev, unsigned *, unsigned *); int nvmlDeviceGetDecoderUtilization(dev, unsigned *, unsigned *);
int nvmlDeviceGetPowerUsage(dev, unsigned *); int nvmlDeviceGetEnforcedPowerLimit(dev, unsigned *);
int nvmlDeviceGetPowerManagementLimit(dev, unsigned *); int nvmlDeviceGetPowerManagementDefaultLimit(dev, unsigned *);
int nvmlDeviceGetPowerManagementLimitConstraints(dev, unsigned *, unsigned *);
int nvmlDeviceGetPerformanceState(dev, int *); int nvmlDeviceGetFanSpeed(dev, unsigned *);
int nvmlDeviceGetClockInfo(dev, int, unsigned *); int nvmlDeviceGetMaxClockInfo(dev, int, unsigned *);
int nvmlDeviceGetCurrentClocksThrottleReasons(dev, unsigned long long *); int nvmlDeviceGetSupportedClocksThrottleReasons(dev, unsigned long long *);
int nvmlDeviceGetCurrPcieLinkGeneration(dev, unsigned *); int nvmlDeviceGetMaxPcieLinkGeneration(dev, unsigned *);
int nvmlDeviceGetGpuMaxPcieLinkGeneration(dev, unsigned *); int nvmlDeviceGetCurrPcieLinkWidth(dev, unsigned *);
int nvmlDeviceGetMaxPcieLinkWidth(dev, unsigned *); int nvmlDeviceGetPcieThroughput(dev, int, unsigned *);
int nvmlDeviceGetDisplayActive(dev, int *); int nvmlDeviceGetDisplayMode(dev, int *); int nvmlDeviceGetPersistenceMode(dev, int *);
int nvmlDeviceGetComputeMode(dev, int *); int nvmlDeviceGetCudaComputeCapability(dev, int *, int *);
int nvmlDeviceGetMigMode(dev, unsigned *, unsigned *); int nvmlDeviceGetEccMode(dev, int *, int *);
int nvmlDeviceGetTotalEccErrors(dev, int, int, unsigned long long *); int nvmlDeviceGetFieldValues(dev, int, struct sample *);
int nvmlDeviceGetComputeRunningProcesses_v3(dev, unsigned *, struct proc *); int nvmlDeviceGetGraphicsRunningProcesses_v3(dev, unsigned *, struct proc *);
/* the exit codes are NVML's own error numbers, as in NVIDIA's */
enum { USAGE = 2, NOT_SUPPORTED = 3, NO_PERMISSION = 4, NOT_FOUND = 6, MORE = 7, NO_DRIVER = 9 };
enum { GRAPHICS, SM, MEMORY, VIDEO };

/* ---- what can be asked of a card, by the names NVIDIA's program gives it */
enum id { TIMESTAMP, DRIVER, COUNT, NAME, SERIAL, UUID, BUS_ID, PCI_DOMAIN, PCI_BUS, PCI_DEVICE, PCI_ID, PCI_SUB, GEN, GEN_MAX, GEN_GPU, GEN_HOST, WIDTH,
    WIDTH_MAX, INDEX, DISPLAY_MODE, DISPLAY_ACTIVE, PERSISTENCE, WINDOWS_ONLY, VBIOS, FAN, PSTATE, REASONS_ALL, REASONS, REASON, MEM_TOTAL, MEM_RESERVED, MEM_USED,
    MEM_FREE, COMPUTE_MODE, COMPUTE_CAP, USE_GPU, USE_MEMORY, USE_ENCODER, USE_DECODER, MIG, MIG_NEXT, ECC, ECC_NEXT, ECC_ERRORS, TEMP, TEMP_MEMORY,
    POWER_MANAGEMENT, POWER, POWER_NOW, LIMIT, LIMIT_ENFORCED, LIMIT_DEFAULT, LIMIT_MIN, LIMIT_MAX, CLOCK, CLOCK_MAX, RX, TX,
    PID, PROGRAM, PROGRAM_MEMORY };
struct field { const char *names, *unit; enum id id; unsigned long long arg; };
static const struct field gpu_fields[] = {
    { "timestamp", 0, TIMESTAMP, 0 }, { "driver_version", 0, DRIVER, 0 }, { "count", 0, COUNT, 0 }, { "name|gpu_name", 0, NAME, 0 },
    { "serial|gpu_serial", 0, SERIAL, 0 }, { "uuid|gpu_uuid", 0, UUID, 0 }, { "pci.bus_id|gpu_bus_id", 0, BUS_ID, 0 }, { "pci.domain", 0, PCI_DOMAIN, 0 },
    { "pci.bus", 0, PCI_BUS, 0 }, { "pci.device", 0, PCI_DEVICE, 0 }, { "pci.device_id", 0, PCI_ID, 0 }, { "pci.sub_device_id", 0, PCI_SUB, 0 },
    { "pcie.link.gen.gpucurrent|pcie.link.gen.current", 0, GEN, 0 }, { "pcie.link.gen.max", 0, GEN_MAX, 0 }, { "pcie.link.gen.gpumax", 0, GEN_GPU, 0 },
    { "pcie.link.gen.hostmax", 0, GEN_HOST, 0 }, { "pcie.link.width.current", 0, WIDTH, 0 }, { "pcie.link.width.max", 0, WIDTH_MAX, 0 }, { "index", 0, INDEX, 0 },
    { "display_mode", 0, DISPLAY_MODE, 0 }, { "display_active", 0, DISPLAY_ACTIVE, 0 }, { "persistence_mode", 0, PERSISTENCE, 0 },
    { "driver_model.current", 0, WINDOWS_ONLY, 0 }, { "driver_model.pending", 0, WINDOWS_ONLY, 0 }, { "vbios_version", 0, VBIOS, 0 }, { "fan.speed", "%", FAN, 0 },
    { "pstate", 0, PSTATE, 0 }, { "clocks_event_reasons.supported|clocks_throttle_reasons.supported", 0, REASONS_ALL, 0 },
    { "clocks_event_reasons.active|clocks_throttle_reasons.active", 0, REASONS, 0 },
#define REASON_(name, bit) { "clocks_event_reasons." name "|clocks_throttle_reasons." name, 0, REASON, bit }
    REASON_("gpu_idle", 0x1), REASON_("applications_clocks_setting", 0x2), REASON_("sw_power_cap", 0x4), REASON_("hw_slowdown", 0x8),
    REASON_("hw_thermal_slowdown", 0x40), REASON_("hw_power_brake_slowdown", 0x80), REASON_("sw_thermal_slowdown", 0x20), REASON_("sync_boost", 0x10),
    { "memory.total", "MiB", MEM_TOTAL, 0 }, { "memory.reserved", "MiB", MEM_RESERVED, 0 }, { "memory.used", "MiB", MEM_USED, 0 }, { "memory.free", "MiB", MEM_FREE, 0 },
    { "compute_mode", 0, COMPUTE_MODE, 0 }, { "compute_cap", 0, COMPUTE_CAP, 0 }, { "utilization.gpu", "%", USE_GPU, 0 }, { "utilization.memory", "%", USE_MEMORY, 0 },
    { "utilization.encoder", "%", USE_ENCODER, 0 }, { "utilization.decoder", "%", USE_DECODER, 0 }, { "mig.mode.current", 0, MIG, 0 }, { "mig.mode.pending", 0, MIG_NEXT, 0 },
    { "ecc.mode.current", 0, ECC, 0 }, { "ecc.mode.pending", 0, ECC_NEXT, 0 }, { "ecc.errors.uncorrected.volatile.total", 0, ECC_ERRORS, 0 },
    { "temperature.gpu", 0, TEMP, 0 }, { "temperature.memory", 0, TEMP_MEMORY, 0 }, { "power.management", 0, POWER_MANAGEMENT, 0 },
    { "power.draw", "W", POWER, 0 }, { "power.draw.average", "W", POWER_NOW, 185 }, { "power.draw.instant", "W", POWER_NOW, 186 }, { "power.limit", "W", LIMIT, 0 },
    { "enforced.power.limit", "W", LIMIT_ENFORCED, 0 }, { "power.default_limit", "W", LIMIT_DEFAULT, 0 }, { "power.min_limit", "W", LIMIT_MIN, 0 },
    { "power.max_limit", "W", LIMIT_MAX, 0 }, { "clocks.current.graphics|clocks.gr", "MHz", CLOCK, GRAPHICS }, { "clocks.current.sm|clocks.sm", "MHz", CLOCK, SM },
    { "clocks.current.memory|clocks.mem", "MHz", CLOCK, MEMORY }, { "clocks.current.video|clocks.video", "MHz", CLOCK, VIDEO },
    { "clocks.max.graphics|clocks.max.gr", "MHz", CLOCK_MAX, GRAPHICS }, { "clocks.max.sm", "MHz", CLOCK_MAX, SM }, { "clocks.max.memory|clocks.max.mem", "MHz", CLOCK_MAX, MEMORY },
    { 0, 0, 0, 0 } };
static const struct field app_fields[] = {
    { "timestamp", 0, TIMESTAMP, 0 }, { "gpu_name", 0, NAME, 0 }, { "gpu_bus_id", 0, BUS_ID, 0 }, { "gpu_serial", 0, SERIAL, 0 }, { "gpu_uuid", 0, UUID, 0 },
    { "pid", 0, PID, 0 }, { "process_name|name", 0, PROGRAM, 0 }, { "used_gpu_memory|used_memory", "MiB", PROGRAM_MEMORY, 0 }, { 0, 0, 0, 0 } };
struct card { unsigned index; dev d; };
static struct card cards[64]; static unsigned ncards;

static int link_gen(dev d, unsigned *link, unsigned *gpu) { int rc = nvmlDeviceGetMaxPcieLinkGeneration(d, link); return rc ? rc : nvmlDeviceGetGpuMaxPcieLinkGeneration(d, gpu); }
static int memory(dev d, struct mem2 *m)
{
    memset(m, 0, sizeof *m); m->version = sizeof *m | 2u << 24;
    if (!nvmlDeviceGetMemoryInfo_v2(d, m)) return 0;
    struct mem1 o; int rc = nvmlDeviceGetMemoryInfo(d, &o);   /* a driver of before that question */
    if (!rc) { m->total = o.total; m->free = o.free; m->used = o.used; m->reserved = 0; }
    return rc;
}
static int sample(dev d, unsigned id, unsigned *v)
{
    struct sample s; memset(&s, 0, sizeof s); s.id = id;
    int rc = nvmlDeviceGetFieldValues(d, 1, &s); *v = s.v.u;
    return rc ? rc : s.rc;
}
static void program(unsigned pid, char *o, size_t n)
{
#ifdef __APPLE__
    char path[PROC_PIDPATHINFO_MAXSIZE]; if (proc_pidpath((int)pid, path, sizeof path) > 0) { snprintf(o, n, "%s", path); return; }
#endif
    if (nvmlSystemGetProcessName(pid, o, (unsigned)n) || !*o) snprintf(o, n, "[Not Found]");
}
/* get: the text of field f for card c (and program p), without its unit; or the error NVML gives */
static int get(const struct field *f, const struct card *c, const struct proc *p, char *o, size_t n)
{
    dev d = c->d; int rc, a = 0, b = 0; unsigned u = 0, w = 0; unsigned long long r = 0; struct pci pci; struct mem2 m; struct util use;
#define SAY(call, ...) do { if ((rc = (call))) return rc; snprintf(o, n, __VA_ARGS__); return 0; } while (0)
#define WATTS(call) SAY(call, "%u.%02u", (u + 5) / 1000, (u + 5) / 10 % 100)
#define ON(v) (v) ? "Enabled" : "Disabled"
#define PCI(...) do { memset(&pci, 0, sizeof pci); SAY(nvmlDeviceGetPciInfo_v3(d, &pci), __VA_ARGS__); } while (0)
    switch (f->id) {
    case TIMESTAMP: { struct timeval t; gettimeofday(&t, NULL); time_t s = t.tv_sec; char h[32]; strftime(h, sizeof h, "%Y/%m/%d %H:%M:%S", localtime(&s)); SAY(0, "%s.%03d", h, (int)(t.tv_usec / 1000)); }
    case DRIVER: return nvmlSystemGetDriverVersion(o, (unsigned)n);
    case COUNT: SAY(nvmlDeviceGetCount_v2(&u), "%u", u);
    case NAME: return nvmlDeviceGetName(d, o, (unsigned)n);
    case SERIAL: return nvmlDeviceGetSerial(d, o, (unsigned)n);
    case UUID: return nvmlDeviceGetUUID(d, o, (unsigned)n);
    case VBIOS: return nvmlDeviceGetVbiosVersion(d, o, (unsigned)n);
    case INDEX: SAY(0, "%u", c->index);
    case BUS_ID: PCI("%s", pci.bus_id);
    case PCI_DOMAIN: PCI("0x%04X", pci.domain);
    case PCI_BUS: PCI("0x%02X", pci.bus);
    case PCI_DEVICE: PCI("0x%02X", pci.device);
    case PCI_ID: PCI("0x%08X", pci.id);
    case PCI_SUB: PCI("0x%08X", pci.sub);
    case GEN: SAY(nvmlDeviceGetCurrPcieLinkGeneration(d, &u), "%u", u);
    case GEN_MAX: SAY(nvmlDeviceGetMaxPcieLinkGeneration(d, &u), "%u", u);
    case GEN_GPU: SAY(nvmlDeviceGetGpuMaxPcieLinkGeneration(d, &u), "%u", u);
    case GEN_HOST: if ((rc = link_gen(d, &u, &w))) return rc;   /* NVML does not give the board's: known only where it is what holds the card back */
        if (u >= w) return NOT_SUPPORTED;
        SAY(0, "%u", u);
    case WIDTH: SAY(nvmlDeviceGetCurrPcieLinkWidth(d, &u), "%u", u);
    case WIDTH_MAX: SAY(nvmlDeviceGetMaxPcieLinkWidth(d, &u), "%u", u);
    case DISPLAY_MODE: SAY(nvmlDeviceGetDisplayMode(d, &a), "%s", ON(a));
    case DISPLAY_ACTIVE: SAY(nvmlDeviceGetDisplayActive(d, &a), "%s", ON(a));
    case PERSISTENCE: SAY(nvmlDeviceGetPersistenceMode(d, &a), "%s", ON(a));
    case WINDOWS_ONLY: return NOT_SUPPORTED;
    case FAN: SAY(nvmlDeviceGetFanSpeed(d, &u), "%u", u);
    case PSTATE: SAY(nvmlDeviceGetPerformanceState(d, &a), "P%d", a);
    case REASONS_ALL: SAY(nvmlDeviceGetSupportedClocksThrottleReasons(d, &r), "0x%016llX", r);
    case REASONS: SAY(nvmlDeviceGetCurrentClocksThrottleReasons(d, &r), "0x%016llX", r);
    case REASON: SAY(nvmlDeviceGetCurrentClocksThrottleReasons(d, &r), "%s", r & f->arg ? "Active" : "Not Active");
    case MEM_TOTAL: SAY(memory(d, &m), "%llu", m.total >> 20);
    case MEM_RESERVED: SAY(memory(d, &m), "%llu", m.reserved >> 20);
    case MEM_USED: SAY(memory(d, &m), "%llu", m.used >> 20);
    case MEM_FREE: SAY(memory(d, &m), "%llu", m.free >> 20);
    case COMPUTE_MODE: { static const char *const s[] = { "Default", "Exclusive_Thread", "Prohibited", "Exclusive_Process" }; SAY(nvmlDeviceGetComputeMode(d, &a), "%s", s[a & 3]); }
    case COMPUTE_CAP: SAY(nvmlDeviceGetCudaComputeCapability(d, &a, &b), "%d.%d", a, b);
    case USE_GPU: SAY(nvmlDeviceGetUtilizationRates(d, &use), "%u", use.gpu);
    case USE_MEMORY: SAY(nvmlDeviceGetUtilizationRates(d, &use), "%u", use.memory);
    case USE_ENCODER: SAY(nvmlDeviceGetEncoderUtilization(d, &u, &w), "%u", u);
    case USE_DECODER: SAY(nvmlDeviceGetDecoderUtilization(d, &u, &w), "%u", u);
    case MIG: SAY(nvmlDeviceGetMigMode(d, &u, &w), "%s", ON(u));
    case MIG_NEXT: SAY(nvmlDeviceGetMigMode(d, &u, &w), "%s", ON(w));
    case ECC: SAY(nvmlDeviceGetEccMode(d, &a, &b), "%s", ON(a));
    case ECC_NEXT: SAY(nvmlDeviceGetEccMode(d, &a, &b), "%s", ON(b));
    case ECC_ERRORS: SAY(nvmlDeviceGetTotalEccErrors(d, 1, 0, &r), "%llu", r);
    case TEMP: SAY(nvmlDeviceGetTemperature(d, 0, &u), "%u", u);
    case TEMP_MEMORY: SAY(sample(d, 82, &u), "%u", u);
    case POWER_MANAGEMENT: SAY(nvmlDeviceGetPowerManagementLimit(d, &u), "Enabled");
    case POWER: WATTS(nvmlDeviceGetPowerUsage(d, &u));
    case POWER_NOW: WATTS(sample(d, (unsigned)f->arg, &u));
    case LIMIT: WATTS(nvmlDeviceGetPowerManagementLimit(d, &u));
    case LIMIT_ENFORCED: WATTS(nvmlDeviceGetEnforcedPowerLimit(d, &u));
    case LIMIT_DEFAULT: WATTS(nvmlDeviceGetPowerManagementDefaultLimit(d, &u));
    case LIMIT_MIN: WATTS(nvmlDeviceGetPowerManagementLimitConstraints(d, &u, &w));
    case LIMIT_MAX: WATTS(nvmlDeviceGetPowerManagementLimitConstraints(d, &w, &u));
    case CLOCK: SAY(nvmlDeviceGetClockInfo(d, (int)f->arg, &u), "%u", u);
    case CLOCK_MAX: SAY(nvmlDeviceGetMaxClockInfo(d, (int)f->arg, &u), "%u", u);
    case TX: SAY(nvmlDeviceGetPcieThroughput(d, 0, &u), "%u", u / 1000);
    case RX: SAY(nvmlDeviceGetPcieThroughput(d, 1, &u), "%u", u / 1000);
    case PID: SAY(0, "%u", p->pid);
    case PROGRAM: program(p->pid, o, n); return 0;
    case PROGRAM_MEMORY: SAY(p->used == ~0ull ? NOT_SUPPORTED : 0, "%llu", p->used >> 20);
    }
    return NOT_SUPPORTED;
}
/* text: the field by name, with its unit; `no` where the driver does not give it */
static const struct field *find(const struct field *t, const char *name, size_t len)
{
    for (; t->names; t++)
        for (const char *p = t->names, *e; *p; p = *e ? e + 1 : e) { e = strchr(p, '|'); if (!e) e = p + strlen(p); if ((size_t)(e - p) == len && !strncmp(p, name, len)) return t; }
    return NULL;
}
static const char *text(const struct card *c, const char *name, const char *no, const char *unit, char *o, size_t n)
{
    const struct field *f = find(gpu_fields, name, strlen(name)); char v[256] = "";
    if (!f || get(f, c, NULL, v, sizeof v)) snprintf(o, n, "%s", no); else snprintf(o, n, "%s%s", v, unit);
    return o;
}
/* whole: the same without decimals, as the table and the monitor print watts */
static const char *whole(const struct card *c, const char *name, const char *no, const char *unit, char *o, size_t n)
{
    char v[64]; text(c, name, "", "", v, sizeof v); if (!*v) snprintf(o, n, "%s", no); else snprintf(o, n, "%d%s", atoi(v), unit);
    return o;
}

/* ---- the programs on a card */
struct program { struct proc p; char type[4]; };
static unsigned programs(dev d, int graphics, struct program *out, unsigned max)
{
    unsigned n = 0;
    for (int k = 0; k <= graphics; k++) {
        unsigned c = 0, room; struct proc *p = NULL; int rc;
        do { room = c = c ? c + 8 : 64; free(p); p = calloc(c, sizeof *p); rc = !p ? MORE : k ? nvmlDeviceGetGraphicsRunningProcesses_v3(d, &c, p) : nvmlDeviceGetComputeRunningProcesses_v3(d, &c, p); } while (p && rc == MORE && room < 65536);
        for (unsigned i = 0; !rc && i < c; i++) {
            unsigned j = 0; while (j < n && out[j].p.pid != p[i].pid) j++;
            if (j == n) { if (n == max) break; out[n].p = p[i]; strcpy(out[n++].type, k ? "G" : "C"); } else if (k && out[j].type[0] == 'C') strcpy(out[j].type, "C+G");
        }
        free(p);
    }
    return n;
}

/* ---- the forms it answers in */
static int query(const struct field *table, const char *list, int header, int units)
{
    const struct field *f[128]; unsigned n = 0;
    for (const char *p = list; *p && n < 128;) {
        while (*p == ' ' || *p == ',') p++;
        size_t len = strcspn(p, ","); const char *next = p + len; while (len && p[len - 1] == ' ') len--;
        if (len && !(f[n++] = find(table, p, len))) return printf("Field \"%.*s\" is not a valid field to query.\n\n", (int)len, p), USAGE;
        p = next;
    }
    if (!n) return printf("No fields to query.\n"), USAGE;
    for (unsigned i = 0; header && i < n; i++) {
        const char *name = f[i]->names; int len = (int)strcspn(name, "|");
        printf("%s%.*s", i ? ", " : "", len, name); if (f[i]->unit) printf(" [%s]", f[i]->unit);
    }
    if (header) putchar('\n');
    static struct program ps[1024];
    for (unsigned c = 0; c < ncards; c++) {
        const unsigned rows = table == app_fields ? programs(cards[c].d, 0, ps, 1024) : 1;
        for (unsigned r = 0; r < rows; r++)
            for (unsigned i = 0; i < n; i++) {
                char v[4096] = ""; const int rc = get(f[i], &cards[c], &ps[r].p, v, sizeof v);
                printf("%s%s%s%s%s", i ? ", " : "", rc ? "[N/A]" : v, rc || !units || !f[i]->unit ? "" : " ", rc || !units || !f[i]->unit ? "" : f[i]->unit, i + 1 < n ? "" : "\n");
            }
    }
    return 0;
}
static void versions(char *driver, char *nvml, char *cuda, size_t n)
{
    int v = 0; char full[96] = "", *dot; driver[0] = nvml[0] = 0; nvmlSystemGetDriverVersion(driver, (unsigned)n); nvmlSystemGetNVMLVersion(full, sizeof full);
    if ((dot = strchr(full, '.'))) { snprintf(nvml, n, "%s", dot + 1); if ((dot = strchr(nvml, '.')) && (dot = strchr(dot + 1, '.'))) *dot = 0; }   /* "13.620.85.02": CUDA's major, then its own */
    if (nvmlSystemGetCudaDriverVersion_v2(&v)) snprintf(cuda, n, "N/A"); else snprintf(cuda, n, "%d.%d", v / 1000, v % 1000 / 10);
}
static int table(void)
{
    char driver[96], nvml[96], cuda[96], now[64], a[256], b[96], c[96], e[96], f[96], m[96]; time_t t = time(NULL);
    static const char line[] = "+-----------------------------------------------------------------------------------------+\n", three[] = "+-----------------------------------------+------------------------+----------------------+\n";
    versions(driver, nvml, cuda, sizeof driver); strftime(now, sizeof now, "%a %b %e %H:%M:%S %Y", localtime(&t));
    printf("%s       \n%s| NVIDIA-SMI %-23sDriver Version: %-15sCUDA Version: %-9s|\n%s", now, line, driver, driver, cuda, three);
    printf("| GPU  Name                 Persistence-M | Bus-Id          Disp.A | Volatile Uncorr. ECC |\n| Fan  Temp   Perf          Pwr:Usage/Cap |           Memory-Usage | GPU-Util  Compute M. |\n"
           "|                                         |                        |               MIG M. |\n|=========================================+========================+======================|\n");
    for (unsigned i = 0; i < ncards; i++) {
        const struct card *g = &cards[i]; int on = 0;
        text(g, "name", "N/A", "", a, sizeof a); if (strlen(a) > 27) strcpy(a + 24, "...");
        printf("|%4u  %-30.30s%4s |", g->index, a, nvmlDeviceGetPersistenceMode(g->d, &on) ? "N/A" : on ? "On" : "Off");
        printf("   %-16.16s %3s |", text(g, "pci.bus_id", "N/A", "", b, sizeof b), nvmlDeviceGetDisplayActive(g->d, &on) ? "N/A" : on ? "On" : "Off");
        printf("%21.21s |\n", text(g, "ecc.errors.uncorrected.volatile.total", "N/A", "", c, sizeof c));
        printf("| %3s  %4s    %-3s%15s / %5s |", text(g, "fan.speed", "N/A", "%", a, sizeof a), text(g, "temperature.gpu", "N/A", "C", b, sizeof b), text(g, "pstate", "N/A", "", c, sizeof c),
               whole(g, "power.draw", "N/A", "W", e, sizeof e), whole(g, "enforced.power.limit", "N/A", "W", f, sizeof f));
        printf("%11s / %9s |", text(g, "memory.used", "N/A", "MiB", a, sizeof a), text(g, "memory.total", "N/A", "MiB", b, sizeof b));
        text(g, "compute_mode", "N/A", "", m, sizeof m); printf("%8s %12.12s |\n", text(g, "utilization.gpu", "N/A", "%", c, sizeof c), !strcmp(m, "Exclusive_Process") ? "E. Process" : !strcmp(m, "Exclusive_Thread") ? "E. Thread" : m);
        printf("|                                         |                        |%21.21s |\n%s", text(g, "mig.mode.current", "N/A", "", e, sizeof e), three);
    }
    printf("%*s\n%s| Processes:                                                                              |\n|  GPU   GI   CI        PID   Type   Process name                              GPU Memory |\n"
           "|        ID   ID                                                               Usage      |\n|=========================================================================================|\n", 89, "", line);
    static struct program ps[1024]; unsigned any = 0;
    for (unsigned i = 0; i < ncards; i++)
        for (unsigned j = 0, n = programs(cards[i].d, 1, ps, 1024); j < n; j++, any++) {
            char path[4096], used[32] = "N/A"; program(ps[j].p.pid, path, sizeof path); const size_t len = strlen(path);
            if (ps[j].p.used != ~0ull) snprintf(used, sizeof used, "%lluMiB", ps[j].p.used >> 20);
            char name[48]; if (len > 38) snprintf(name, sizeof name, "...%.35s", path + len - 35); else snprintf(name, sizeof name, "%.38s", path);   /* the end of the path is what names it */
            printf("|%5u   N/A  N/A %9u %6s   %-38s%14s |\n", cards[i].index, ps[j].p.pid, ps[j].type, name, used);
        }
    if (!any) printf("|  %-87s|\n", "No running processes found");
    printf("%s", line);
    return 0;
}
/* the whole report. A row that starts with no field is the title of the ones below it; parts are what -d chooses */
static const struct { const char *part; int depth; const char *label, *field; } report[] = {
    { "", 4, "Product Name", "name" }, { "", 4, "Display Active", "display_active" }, { "", 4, "Persistence Mode", "persistence_mode" }, { "", 4, "MIG Mode", "mig.mode.current" },
    { "", 4, "GPU UUID", "uuid" }, { "", 4, "VBIOS Version", "vbios_version" }, { "", 4, "PCI", 0 }, { "", 8, "Bus Id", "pci.bus_id" }, { "", 8, "Device Id", "pci.device_id" },
    { "", 8, "Sub System Id", "pci.sub_device_id" }, { "", 8, "PCIe Generation, Max", "pcie.link.gen.max" }, { "", 8, "PCIe Generation, Current", "pcie.link.gen.current" },
    { "", 8, "PCIe Generation, Device Max", "pcie.link.gen.gpumax" }, { "", 8, "Link Width, Max", "pcie.link.width.max" }, { "", 8, "Link Width, Current", "pcie.link.width.current" },
    { "", 4, "Fan Speed", "fan.speed" }, { "PERFORMANCE", 4, "Performance State", "pstate" }, { "PERFORMANCE", 4, "Clocks Event Reasons", 0 }, { "PERFORMANCE", 8, "Idle", "clocks_event_reasons.gpu_idle" },
    { "PERFORMANCE", 8, "Applications Clocks Setting", "clocks_event_reasons.applications_clocks_setting" }, { "PERFORMANCE", 8, "SW Power Cap", "clocks_event_reasons.sw_power_cap" },
    { "PERFORMANCE", 8, "HW Slowdown", "clocks_event_reasons.hw_slowdown" }, { "PERFORMANCE", 8, "HW Thermal Slowdown", "clocks_event_reasons.hw_thermal_slowdown" },
    { "PERFORMANCE", 8, "HW Power Brake Slowdown", "clocks_event_reasons.hw_power_brake_slowdown" }, { "PERFORMANCE", 8, "Sync Boost", "clocks_event_reasons.sync_boost" },
    { "PERFORMANCE", 8, "SW Thermal Slowdown", "clocks_event_reasons.sw_thermal_slowdown" }, { "MEMORY", 4, "FB Memory Usage", 0 }, { "MEMORY", 8, "Total", "memory.total" },
    { "MEMORY", 8, "Reserved", "memory.reserved" }, { "MEMORY", 8, "Used", "memory.used" }, { "MEMORY", 8, "Free", "memory.free" }, { "COMPUTE", 4, "Compute Mode", "compute_mode" },
    { "UTILIZATION", 4, "Utilization", 0 }, { "UTILIZATION", 8, "GPU", "utilization.gpu" }, { "UTILIZATION", 8, "Memory", "utilization.memory" }, { "UTILIZATION", 8, "Encoder", "utilization.encoder" },
    { "UTILIZATION", 8, "Decoder", "utilization.decoder" }, { "TEMPERATURE", 4, "Temperature", 0 }, { "TEMPERATURE", 8, "GPU Current Temp", "temperature.gpu" },
    { "TEMPERATURE", 8, "Memory Current Temp", "temperature.memory" }, { "POWER", 4, "GPU Power Readings", 0 }, { "POWER", 8, "Average Power Draw", "power.draw" },
    { "POWER", 8, "Instantaneous Power Draw", "power.draw.instant" }, { "POWER", 8, "Current Power Limit", "enforced.power.limit" }, { "POWER", 8, "Requested Power Limit", "power.limit" },
    { "POWER", 8, "Default Power Limit", "power.default_limit" }, { "POWER", 8, "Min Power Limit", "power.min_limit" }, { "POWER", 8, "Max Power Limit", "power.max_limit" },
    { "CLOCK", 4, "Clocks", 0 }, { "CLOCK", 8, "Graphics", "clocks.gr" }, { "CLOCK", 8, "SM", "clocks.sm" }, { "CLOCK", 8, "Memory", "clocks.mem" }, { "CLOCK", 8, "Video", "clocks.video" },
    { "CLOCK", 4, "Max Clocks", 0 }, { "CLOCK", 8, "Graphics", "clocks.max.gr" }, { "CLOCK", 8, "SM", "clocks.max.sm" }, { "CLOCK", 8, "Memory", "clocks.max.mem" } };
static int asked(const char *parts, const char *part)
{
    if (!parts) return 1;
    for (const char *p = parts; *p; p += strcspn(p, ","), p += *p == ',') if (*part && strcspn(p, ",") == strlen(part) && !strncasecmp(p, part, strlen(part))) return 1;
    return 0;
}
static int full(const char *parts)
{
    char driver[96], nvml[96], cuda[96], now[64], v[256]; time_t t = time(NULL); versions(driver, nvml, cuda, sizeof driver); strftime(now, sizeof now, "%a %b %e %H:%M:%S %Y", localtime(&t));
    printf("\n==============NVSMI LOG==============\n\n%-42s: %s\n%-42s: %s\n%-42s: %s\n\n%-42s: %u\n", "Timestamp", now, "Driver Version", driver, "CUDA Version", cuda, "Attached GPUs", ncards);
    for (unsigned i = 0; i < ncards; i++) {
        printf("GPU %s\n", text(&cards[i], "pci.bus_id", "N/A", "", v, sizeof v));
        for (size_t r = 0; r < sizeof report / sizeof *report; r++) {
            if (!asked(parts, report[r].part)) continue;
            const char *name = report[r].field, *unit = name ? find(gpu_fields, name, strlen(name))->unit : NULL; char u[8] = ""; if (unit) snprintf(u, sizeof u, " %s", unit);
            if (!name) printf("%*s%s\n", report[r].depth, "", report[r].label);
            else printf("%*s%-*s: %s%s\n", report[r].depth, "", 42 - report[r].depth, report[r].label, text(&cards[i], name, "N/A", u, v, sizeof v), !strncmp(name, "temperature", 11) && strcmp(v, "N/A") ? " C" : "");
        }
        static struct program ps[1024]; const unsigned n = asked(parts, "PIDS") ? programs(cards[i].d, 1, ps, 1024) : 0;
        if (asked(parts, "PIDS")) printf("    %-38s%s\n", "Processes", n ? "" : ": None");
        for (unsigned j = 0; j < n; j++) {
            char path[4096]; program(ps[j].p.pid, path, sizeof path);
            printf("        %-34s: %u\n            %-30s: %s\n            %-30s: %s\n            %-30s: ", "Process ID", ps[j].p.pid, "Type", ps[j].type, "Name", path, "Used GPU Memory");
            if (ps[j].p.used == ~0ull) printf("N/A\n"); else printf("%llu MiB\n", ps[j].p.used >> 20);
        }
        putchar('\n');
    }
    return 0;
}
static const struct { char group; const char *head, *unit; struct field f; } monitor[] = {
    { 'p', "pwr", "W", { 0, 0, POWER, 0 } }, { 'p', "gtemp", "C", { 0, 0, TEMP, 0 } }, { 'p', "mtemp", "C", { 0, 0, TEMP_MEMORY, 0 } }, { 'u', "sm", "%", { 0, 0, USE_GPU, 0 } },
    { 'u', "mem", "%", { 0, 0, USE_MEMORY, 0 } }, { 'u', "enc", "%", { 0, 0, USE_ENCODER, 0 } }, { 'u', "dec", "%", { 0, 0, USE_DECODER, 0 } }, { 'c', "mclk", "MHz", { 0, 0, CLOCK, MEMORY } },
    { 'c', "pclk", "MHz", { 0, 0, CLOCK, GRAPHICS } }, { 'm', "fb", "MB", { 0, 0, MEM_USED, 0 } }, { 't', "rxpci", "MB/s", { 0, 0, RX, 0 } }, { 't', "txpci", "MB/s", { 0, 0, TX, 0 } } };
static int dmon(const char *groups, long times, unsigned every)
{
    const size_t n = sizeof monitor / sizeof *monitor;
    for (long k = 0; !times || k < times; k++) {
        if (k) sleep(every);
        if (k % 20 == 0) {
            printf("# gpu"); for (size_t i = 0; i < n; i++) if (strchr(groups, monitor[i].group)) printf("%8s", monitor[i].head);
            printf("\n# Idx"); for (size_t i = 0; i < n; i++) if (strchr(groups, monitor[i].group)) printf("%8s", monitor[i].unit);
            putchar('\n');
        }
        for (unsigned c = 0; c < ncards; c++) {
            printf("%5u", cards[c].index);
            for (size_t i = 0; i < n; i++) {
                char v[64] = ""; if (!strchr(groups, monitor[i].group)) continue;
                if (get(&monitor[i].f, &cards[c], NULL, v, sizeof v)) strcpy(v, "-"); else v[strcspn(v, ".")] = 0;
                printf("%8s", v);
            }
            putchar('\n');
        }
        fflush(stdout);
    }
    return 0;
}
static int list(void)
{
    char name[96], uuid[96];
    for (unsigned i = 0; i < ncards; i++) printf("GPU %u: %s (UUID: %s)\n", cards[i].index, text(&cards[i], "name", "N/A", "", name, sizeof name), text(&cards[i], "uuid", "N/A", "", uuid, sizeof uuid));
    return 0;
}
static int fields(const struct field *f, const char *what)
{
    printf("List of valid properties to query for the switch \"--query-%s=\":\n\n", what);
    for (; f->names; f++) { for (const char *p = f->names; *p; p += strcspn(p, "|"), p += *p == '|') printf("%s\"%.*s\"", p == f->names ? "" : " or ", (int)strcspn(p, "|"), p); printf("%s%s%s\n", f->unit ? " [" : "", f->unit ? f->unit : "", f->unit ? "]" : ""); }
    return 0;
}
static int help(void)
{
    printf("NVIDIA System Management Interface, for macOS (xnu-nvg): what NVIDIA's NVML says of the cards. It only reads.\n\n"
           "nvidia-smi [OPTION1 [ARG1]] [OPTION2 [ARG2]] ...\n\n"
           "    <no arguments>                the table of the cards and the programs on them\n"
           "    -L, --list-gpus               each card and its UUID\n"
           "    -q, --query                   the whole report; -d, --display= MEMORY, UTILIZATION, TEMPERATURE, POWER, CLOCK, COMPUTE, PIDS, PERFORMANCE: only that\n"
           "    --query-gpu=FIELD,...         those of each card; --help-query-gpu lists them\n"
           "    --query-compute-apps=FIELD,.. those of each program that computes; --help-query-compute-apps lists them\n"
           "    --format=csv[,noheader][,nounits]   goes with both\n"
           "    dmon [-s pucmt] [-c TIMES] [-d SECONDS]   one line per card and second\n"
           "    -i, --id=                     only these cards: number, UUID or PCI bus id\n"
           "    -l, --loop=SECONDS, -lms, --loop-ms=MILLISECONDS   again and again\n"
           "    -f, --filename=               write to a file\n"
           "    --cuda-check                  does CUDA start? each step, and PASS or FAIL (only in this nvidia-smi)\n"
           "    --version, -h, --help\n");
    return 0;
}

static int choose(const char *ids)   /* which cards, in the order asked */
{
    unsigned all = 0; int rc = nvmlDeviceGetCount_v2(&all); if (rc) return rc;
    for (const char *p = ids ? ids : ""; ids ? *p : ncards < all; p += strcspn(p, ","), p += *p == ',') {
        const size_t len = strcspn(p, ","); int found = 0; char *end; const unsigned long number = strtoul(p, &end, 10);
        for (unsigned i = 0; i < all && ncards < 64 && !found; i++) {
            struct card c = { ids ? i : ncards, NULL }; char uuid[96] = "", bus[96] = ""; if ((rc = nvmlDeviceGetHandleByIndex_v2(c.index, &c.d))) return rc;
            if (ids && !((size_t)(end - p) == len && number == i)) {
                text(&c, "uuid", "", "", uuid, sizeof uuid); text(&c, "pci.bus_id", "", "", bus, sizeof bus); const size_t b = strlen(bus);
                if (!(strlen(uuid) == len && !strncasecmp(uuid, p, len)) && !(len >= 7 && b >= len && !strncasecmp(bus + b - len, p, len))) continue;   /* the bus with its domain or without */
            }
            cards[ncards++] = c; found = 1;
        }
        if (!found) { ncards = 0; break; }
    }
    if (!ncards) { printf("No devices were found\n"); return NOT_FOUND; }
    return 0;
}
/* --cuda-check, this one's own: does CUDA start on this card? What every program does first (cuInit, the card, its context)
 * and memory written by the card and read back, each step with CUDA's own error. One line for each and PASS or FAIL at the end:
 * xnvg informe keeps it. CUDA is opened here and not linked: nvidia-smi answers without it. */
#ifndef CUDA_LIBRARY
#define CUDA_LIBRARY "/usr/local/cuda/lib/libcuda.1.dylib"
#endif
static int cuda_check(void)
{
    void *h = dlopen(CUDA_LIBRARY, RTLD_NOW | RTLD_LOCAL), *ctx = NULL; int e = 0, cards = 0, dev = 0, major = 0, minor = 0; unsigned got[2] = { 0, 0 }; unsigned long long m = 0;
    setvbuf(stdout, NULL, _IOLBF, 0);   /* a step that never comes back is the one after the last line */
    if (!h) return printf("CUDA_CHECK FAIL the library does not open: %s\n", dlerror()), 1;
#define STEP(name, type, ...) do { int (*f) type; *(void **)&f = dlsym(h, #name); e = f ? f(__VA_ARGS__) : -1; \
        printf("CUDA_CHECK %s %d\n", #name, e); if (e) return printf("CUDA_CHECK FAIL %s, CUDA error %d\n", #name, e), 1; } while (0)
    STEP(cuInit, (unsigned), 0);
    STEP(cuDeviceGetCount, (int *), &cards);
    if (!cards) return printf("CUDA_CHECK FAIL no card\n"), 1;
    STEP(cuDeviceGet, (int *, int), &dev, 0);
    STEP(cuDeviceGetAttribute, (int *, int, int), &major, 75, dev); STEP(cuDeviceGetAttribute, (int *, int, int), &minor, 76, dev);   /* the compute capability */
    STEP(cuDevicePrimaryCtxRetain, (void **, int), &ctx, dev);
    STEP(cuCtxPushCurrent_v2, (void *), ctx);
    STEP(cuMemAlloc_v2, (unsigned long long *, size_t), &m, 1 << 20);
    STEP(cuMemsetD32_v2, (unsigned long long, unsigned, size_t), m, 0x600dcafeu, 1 << 18);
    STEP(cuMemcpyDtoH_v2, (void *, unsigned long long, size_t), got, m + (1 << 20) - sizeof got, sizeof got);
    STEP(cuMemFree_v2, (unsigned long long), m);
    STEP(cuDevicePrimaryCtxRelease_v2, (int), dev);
#undef STEP
    if (got[0] != 0x600dcafeu || got[1] != got[0]) return printf("CUDA_CHECK FAIL the memory reads back 0x%x\n", got[0]), 1;
    return printf("CUDA_CHECK PASS %d card(s), sm_%d%d\n", cards, major, minor), 0;
}
int main(int argc, char **argv)
{
    static const char *const changes[] = { "-pm", "--persistence-mode", "-e", "--ecc-config", "-p", "--reset-ecc-errors", "-c", "--compute-mode", "-pl", "--power-limit", "-lgc", "--lock-gpu-clocks", "-rgc",
        "--reset-gpu-clocks", "-lmc", "--lock-memory-clocks", "-rmc", "--reset-memory-clocks", "-ac", "--applications-clocks", "-rac", "--reset-applications-clocks", "-r", "--gpu-reset", "-am",
        "--accounting-mode", "-caa", "-mig", "--multi-instance-gpu", "-vm", "-gtt", "-dm", "-fdm", "--gom", "drain", "power-smoothing", "power-profiles", 0 };
    const char *gpu = NULL, *apps = NULL, *format = NULL, *ids = NULL, *parts = NULL, *groups = "puc", *file = NULL; long times = 0; unsigned every = 1, loop = 0;
    enum { TABLE, LIST, FULL, VERSION, DMON } what = TABLE;
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i], *v = NULL;
        size_t len = strcspn(a, "="); if (a[0] == '-' && a[1] == '-' && a[len]) v = a + len + 1;
#define IS(s) (strlen(s) == len && !strncmp(a, s, len))
#define VALUE() do { if (!v) v = i + 1 < argc ? argv[++i] : NULL; if (!v || !*v) return printf("Option \"%s\" is missing its value.\n", a), USAGE; } while (0)
        for (const char *const *c = changes; *c && !(what == DMON && IS("-c")); c++) if (IS(*c)) return printf("%s: this nvidia-smi only reads, it does not change the card.\n", *c), NO_PERMISSION;
        if (IS("-h") || IS("--help")) return help();
        if (IS("--cuda-check")) return cuda_check();
        if (IS("--help-query-gpu")) return fields(gpu_fields, "gpu");
        if (IS("--help-query-compute-apps")) return fields(app_fields, "compute-apps");
        if (IS("-L") || IS("--list-gpus")) what = LIST;
        else if (IS("-q") || IS("--query")) what = FULL;
        else if (IS("--version")) what = VERSION;
        else if (IS("dmon") && i == 1) what = DMON;
        else if (IS("--query-gpu")) { VALUE(); gpu = v; }
        else if (IS("--query-compute-apps")) { VALUE(); apps = v; }
        else if (IS("--format")) { VALUE(); format = v; }
        else if (IS("-i") || IS("--id")) { VALUE(); ids = v; }
        else if (IS("-f") || IS("--filename")) { VALUE(); file = v; }
        else if (what == DMON && (IS("-s") || IS("--select"))) { VALUE(); groups = v; }
        else if (what == DMON && (IS("-c") || IS("--count"))) { VALUE(); times = atol(v); }
        else if (what == DMON && (IS("-d") || IS("--delay"))) { VALUE(); every = (unsigned)atoi(v); if (!every) every = 1; }
        else if (IS("-d") || IS("--display")) { VALUE(); parts = v; }
        else if (IS("-l") || IS("--loop") || IS("-lms") || IS("--loop-ms")) {
            const int ms = IS("-lms") || IS("--loop-ms"); if (!v && i + 1 < argc && argv[i + 1][0] != '-') v = argv[++i];
            loop = v ? (unsigned)atoi(v) * (ms ? 1u : 1000u) : 5000u; if (!loop) loop = ms ? 1 : 1000;
        } else return printf("Invalid combination of input arguments. \"%s\" is not in this nvidia-smi. Please run 'nvidia-smi -h' for help.\n", a), USAGE;
    }
    int header = 1, units = 1, csv = 0;
    for (const char *p = format ? format : ""; *p; p += strcspn(p, ","), p += *p == ',') {
        while (*p == ' ') p++;
        size_t len = strcspn(p, ", "); if (len == 3 && !strncmp(p, "csv", 3)) csv = 1; else if (len == 8 && !strncmp(p, "noheader", 8)) header = 0; else if (len == 7 && !strncmp(p, "nounits", 7)) units = 0;
        else return printf("\"%.*s\" is not a format: csv[,noheader][,nounits].\n", (int)len, p), USAGE;
    }
    if ((gpu || apps) && !csv) return printf("\"--format=csv\" has to go with a query.\n"), USAGE;
    if (file && !freopen(file, "w", stdout)) return fprintf(stderr, "nvidia-smi: cannot write to %s\n", file), USAGE;
    int rc = nvmlInit_v2();
    if (rc == NO_DRIVER) return printf("NVIDIA-SMI has failed because it couldn't communicate with the NVIDIA driver. Make sure that the latest NVIDIA driver is installed and running.\n%s\n\n", nvmlErrorString(rc)), rc;
    if (rc) return printf("Failed to initialize NVML: %s\n", nvmlErrorString(rc)), rc;
    if (what == VERSION) {
        char driver[96], nvml[96], cuda[96]; versions(driver, nvml, cuda, sizeof driver);
        printf("NVIDIA-SMI version  : %s\nNVML version        : %s\nDRIVER version      : %s\nCUDA Version        : %s\n", driver, nvml, driver, cuda);
    } else if (!(rc = choose(ids))) {
        for (int first = 1;; first = 0) {
            rc = gpu ? query(gpu_fields, gpu, header && first, units) : apps ? query(app_fields, apps, header && first, units) : what == LIST ? list() : what == FULL ? full(parts) : what == DMON ? dmon(groups, times, every) : table();
            fflush(stdout); if (rc || !loop || what == DMON) break;
            usleep(loop * 1000);
        }
    }
    nvmlShutdown();
    return rc;
}
