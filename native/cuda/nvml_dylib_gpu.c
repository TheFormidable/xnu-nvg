/* GPU check of libnvidia-ml.dylib (NVIDIA's NVML, libnvidia-ml.so.1, behind trampolines) from a native program:
 * the management queries a monitoring tool makes, answered by the vendor library through the RM. */
#include <stdio.h>
#include <string.h>
int nvmlInit_v2(void); int nvmlShutdown(void); const char *nvmlErrorString(int);
int nvmlSystemGetDriverVersion(char *, unsigned); int nvmlSystemGetNVMLVersion(char *, unsigned);
int nvmlDeviceGetCount_v2(unsigned *); int nvmlDeviceGetHandleByIndex_v2(unsigned, void **);
int nvmlDeviceGetName(void *, char *, unsigned); int nvmlDeviceGetUUID(void *, char *, unsigned);
struct mem { unsigned long long total, free, used; }; int nvmlDeviceGetMemoryInfo(void *, struct mem *);
int nvmlDeviceGetTemperature(void *, int, unsigned *);
struct util { unsigned gpu, memory; }; int nvmlDeviceGetUtilizationRates(void *, struct util *);
int nvmlDeviceGetHandleByPciBusId_v2(const char *, void **); int nvmlGetExcludedDeviceCount(unsigned *); int nvmlGetExcludedDeviceInfoByIndex(unsigned, void *);
int nvmlDeviceGetPowerUsage(void *, unsigned *); int nvmlDeviceGetFanSpeed(void *, unsigned *);
#define RT(call) do { int e_ = (call); if (e_) { printf("NVML_DYLIB_GPU REFUSED %s = %d (%s)\n", #call, e_, nvmlErrorString(e_)); return 4; } } while (0)
#define OPT(call, what) do { int e_ = (call); if (e_) printf("libnvidia-ml.dylib: %s not answered: %d (%s)\n", what, e_, nvmlErrorString(e_)); } while (0)
int main(void)
{
    char drv[80] = "", ver[80] = "", name[96] = "", uuid[96] = ""; unsigned n = 0, temp = 0, mw = 0, fan = 0; void *dev = NULL;
    struct mem m = { 0, 0, 0 }; struct util u = { 0, 0 };
    setvbuf(stdout, NULL, _IOLBF, 0);
    RT(nvmlInit_v2()); RT(nvmlSystemGetDriverVersion(drv, sizeof drv)); RT(nvmlSystemGetNVMLVersion(ver, sizeof ver));
    RT(nvmlDeviceGetCount_v2(&n));
    printf("libnvidia-ml.dylib: %u device(s)\n", n);
    if (!n) {   /* why none: a probed GPU that failed to attach is listed as excluded (pciInfo, then uuid at 68) */
        unsigned x = 0; int e = nvmlGetExcludedDeviceCount(&x);
        printf("libnvidia-ml.dylib: excluded count rc=%d n=%u\n", e, x);
        for (unsigned k = 0; !e && k < x && k < 4; k++) { char info[256] = ""; int r = nvmlGetExcludedDeviceInfoByIndex(k, info);
            printf("libnvidia-ml.dylib: excluded %u rc=%d bus=%.32s uuid=%.80s\n", k, r, info + 36, info + 68); }
        /* a probed GPU whose attach failed is kept apart with its error: the lookup by bus answers with it */
        void *h = NULL; int b = nvmlDeviceGetHandleByPciBusId_v2("00000000:01:00.0", &h);
        printf("libnvidia-ml.dylib: by bus 00000000:01:00.0 rc=%d (%s) handle=%p\n", b, nvmlErrorString(b), h);
    }
    RT(nvmlDeviceGetHandleByIndex_v2(0, &dev)); RT(nvmlDeviceGetName(dev, name, sizeof name));
    RT(nvmlDeviceGetUUID(dev, uuid, sizeof uuid)); RT(nvmlDeviceGetMemoryInfo(dev, &m));
    OPT(nvmlDeviceGetTemperature(dev, 0, &temp), "temperature"); OPT(nvmlDeviceGetUtilizationRates(dev, &u), "utilization");
    OPT(nvmlDeviceGetPowerUsage(dev, &mw), "power"); OPT(nvmlDeviceGetFanSpeed(dev, &fan), "fan");
    printf("libnvidia-ml.dylib: NVML %s, driver %s, %u device(s): %s %s\n", ver, drv, n, name, uuid);
    printf("libnvidia-ml.dylib: memory %llu MiB total, %llu used; %u C, gpu %u%%, %.1f W, fan %u%%\n", m.total >> 20, m.used >> 20, temp, u.gpu, mw / 1000.0, fan);
    RT(nvmlShutdown());
    const int ok = n >= 1 && (!strcmp(drv, "620.70.06") || !strcmp(drv, "620.85.02")) && name[0] && !strncmp(uuid, "GPU-", 4) && m.total > (1ull << 30) && m.free <= m.total;
    printf("NVML_DYLIB_GPU %s %s, %llu MiB, driver %s\n", ok ? "PASS" : "FAIL", name, m.total >> 20, drv);
    return !ok;
}
