/* SPDX-License-Identifier: Apache-2.0
 *
 * K1 perf probe: what P-state and clocks the GPU runs at under NVGRM (or NullMoth's NVRM, to compare) (kernel/docs/K1-primer-arranque.md). Read-only:
 * it asks the RM, which asks the GSP, and prints what came back. It sets nothing (no PERF_BOOST, no clock or P-state
 * request), so it can run beside a workload from another process to see whether the clocks rise under load.
 *
 *   k1perf RUN_DIR [--seconds N] [--interval-ms M]       (defaults 30 s, 100 ms; RUN_DIR is created if missing)
 *
 * Each interval: NV2080_CTRL_CMD_PERF_GET_CURRENT_PSTATE and the PMU's clock-domain samples published since the last
 * call (NV2080_CTRL_CMD_CLK_PMUMON_CLK_DOMAINS_GET_SAMPLES: programmed GPC, DRAM and NVD clocks and the active GPC
 * clock). Both are NON_PRIVILEGED and ROUTE_TO_PHYSICAL in 620.70.06. One line per interval in RUN_DIR/perf.log:
 *   PERF t=<s> pstate=P<n>|status=0x<rm> samples=<n> gpc_mhz=<last> active_gpc_mhz=<last> dram_mhz=<last> nvd_mhz=<last>
 * About once a second, the GSP's own utilization samples (NV2080_CTRL_CMD_PERF_GET_GPUMON_PERFMON_UTIL_SAMPLES_V2,
 * what its DVFS sees), averaged over the samples newer than the previous read, in percent:
 *   UTIL t=<s> new=<n> gr=<pct> fb=<pct> nvenc=<pct> nvdec=<pct> nvjpg=<pct> nvofa=<pct>
 * and a summary (min, median, max of the active GPC clock, P-states seen). A value the PMU reports as unsupported
 * prints as "-". Runs as the logged-in user (never root): in the K1 boot over xnvg-v1 (NVGRM), in any other boot over
 * fable-v0 (NullMoth's NVRM), so the same readings can be compared on both kernels. */
#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <sys/stat.h>

#include "nvtypes.h"
#include "nvos.h"
#include "nvlimits.h"
#include "nvmisc.h"
#include "class/cl0080.h"
#include "class/cl2080.h"
#include "ctrl/ctrl2080/ctrl2080clk.h"
#include "ctrl/ctrl2080/ctrl2080perf.h"
#include "ctrl/ctrl2080/ctrl2080gpumon.h"
#include "nv-ioctl.h"
#include "nv_escape.h"
#include "nv-unix-nvos-params-wrappers.h"
#include "rmt_abi.h"

#define NV01_ROOT_CLIENT_CLASS 0x41u
#define MAX_TICKS 36000u

#ifdef __APPLE__
static int journal = -1;
static const struct rmt_adapter *A;
static struct rmt_fable_ctx F;

static double now_s(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + ts.tv_nsec / 1e9;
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

static int esc(uintptr_t c, uint32_t e, void *arg, size_t size) {
    F.status = 0;
    return A->rm(&F, c, e, arg, size);
}
static uint32_t h_next = 0xcaf10001u;
static int rm_alloc(uintptr_t c, NvHandle client, NvHandle parent, NvHandle *obj, NvU32 cls, void *params, NvU32 size) {
    NVOS64_PARAMETERS p;
    memset(&p, 0, sizeof p);
    p.hRoot = client;
    p.hObjectParent = parent;
    p.hObjectNew = *obj ? *obj : (cls == NV01_ROOT_CLIENT_CLASS ? 0 : h_next++);
    p.hClass = cls;
    p.pAllocParms = NV_PTR_TO_NvP64(params);
    p.paramsSize = size;
    int rc = esc(c, NV_ESC_RM_ALLOC, &p, sizeof p);
    if (rc) return rc;
    if (p.status) { LOG("  alloc class 0x%x: RM status 0x%x\n", cls, p.status); return -(int)p.status; }
    *obj = p.hObjectNew;
    return 0;
}
static int rm_free(uintptr_t c, NvHandle client, NvHandle parent, NvHandle obj) {
    NVOS00_PARAMETERS p = { .hRoot = client, .hObjectParent = parent, .hObjectOld = obj };
    int rc = esc(c, NV_ESC_RM_FREE, &p, sizeof p);
    return rc ? rc : (p.status ? -(int)p.status : 0);
}
/* 0 and the RM's status in *status (0 = NV_OK); a transport error is returned as a positive errno. */
static int rm_ctrl(uintptr_t c, NvHandle client, NvHandle obj, NvU32 cmd, void *params, NvU32 size, NvU32 *status) {
    NVOS54_PARAMETERS p;
    memset(&p, 0, sizeof p);
    p.hClient = client;
    p.hObject = obj;
    p.cmd = cmd;
    p.params = NV_PTR_TO_NvP64(params);
    p.paramsSize = size;
    int rc = esc(c, NV_ESC_RM_CONTROL, &p, sizeof p);
    *status = rc ? 0 : p.status;
    return rc;
}

static int pstate_index(NvU32 mask) {
    for (int i = 0; i < 16; i++)
        if (mask == (1u << i)) return i;
    return -1;
}
static void mhz(char *buf, size_t size, NvU32 khz) {
    if (khz == NV2080_CTRL_CLK_PMUMON_CLK_DOMAINS_SAMPLE_INVALID) snprintf(buf, size, "-");
    else snprintf(buf, size, "%u", khz / 1000u);
}
/* The GSP's utilization ring: the samples newer than *last_ns, averaged; prints one UTIL line. */
static NV2080_CTRL_PERF_GET_GPUMON_PERFMON_UTIL_SAMPLES_V2_PARAMS util;
static void util_read(uintptr_t ctl, NvHandle client, NvHandle sub, double t, NvU64 *last_ns, unsigned *failed) {
    NvU32 status = 0;
    memset(&util, 0, sizeof util);
    util.type = NV2080_CTRL_GPUMON_SAMPLE_TYPE_PERFMON_UTIL;
    util.bufSize = sizeof util.samples;
    int rc = rm_ctrl(ctl, client, sub, NV2080_CTRL_CMD_PERF_GET_GPUMON_PERFMON_UTIL_SAMPLES_V2, &util, sizeof util,
                     &status);
    if (rc || status) {
        (*failed)++;
        LOG("UTIL t=%.3f rc=%d/status=0x%x\n", t, rc, status);
        return;
    }
    NvU64 sum[6] = { 0 }, newest = *last_ns;
    unsigned n = 0;
    for (unsigned i = 0; i < NV2080_CTRL_PERF_GPUMON_SAMPLE_COUNT_PERFMON_UTIL; i++) {
        const NV2080_CTRL_PERF_GPUMON_PERFMON_UTIL_SAMPLE *u = &util.samples[i];
        if (!u->base.timeStamp || u->base.timeStamp <= *last_ns) continue;
        sum[0] += u->gr.util; sum[1] += u->fb.util; sum[2] += u->nvenc.util;
        sum[3] += u->nvdec.util; sum[4] += u->nvjpg.util; sum[5] += u->nvofa.util;
        if (u->base.timeStamp > newest) newest = u->base.timeStamp;
        n++;
    }
    *last_ns = newest;
    if (!n) { LOG("UTIL t=%.3f new=0\n", t); return; }
    /* util is percent x 100 */
    LOG("UTIL t=%.3f new=%u gr=%.1f fb=%.1f nvenc=%.1f nvdec=%.1f nvjpg=%.1f nvofa=%.1f\n", t, n, sum[0] / 100.0 / n,
        sum[1] / 100.0 / n, sum[2] / 100.0 / n, sum[3] / 100.0 / n, sum[4] / 100.0 / n, sum[5] / 100.0 / n);
}
static int cmp_u32(const void *a, const void *b) {
    NvU32 x = *(const NvU32 *)a, y = *(const NvU32 *)b;
    return x < y ? -1 : x > y;
}

int main(int argc, char **argv) {
    const char *dir = NULL;
    long seconds = 30, interval_ms = 100;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--seconds") && i + 1 < argc) seconds = strtol(argv[++i], NULL, 10);
        else if (!strcmp(argv[i], "--interval-ms") && i + 1 < argc) interval_ms = strtol(argv[++i], NULL, 10);
        else if (!dir) dir = argv[i];
        else seconds = -1;
    }
    if (!dir || seconds < 1 || seconds > 3600 || interval_ms < 20 || interval_ms > 10000 ||
        (unsigned long)(seconds * 1000 / interval_ms) > MAX_TICKS) {
        fprintf(stderr, "usage: k1perf RUN_DIR [--seconds 1..3600] [--interval-ms 20..10000]\n");
        return 2;
    }
    if (geteuid() == 0) { fprintf(stderr, "k1perf: not as root\n"); return 2; }
    char path[1024];
    snprintf(path, sizeof path, "%s/perf.log", dir);
    if (mkdir(dir, 0755) && errno != EEXIST) {   /* RUN_DIR itself only; its parent must exist */
        fprintf(stderr, "k1perf: %s: %s\n", dir, strerror(errno));
        return 2;
    }
    journal = open(path, O_WRONLY | O_CREAT | O_EXCL, 0644);
    if (journal < 0) { fprintf(stderr, "k1perf: %s: %s (use a new RUN_DIR)\n", path, strerror(errno)); return 2; }
    /* NVGRM in the K1 boot; NullMoth's NVRM (fable-v0) otherwise, to compare the same readings on both kernels. */
    A = rmt_xnvg_present() ? &rmt_xnvg_v1 : &rmt_fable_v0;
    LOG("K1 perf pid %d seconds %ld interval %ld ms adapter %s\n", (int)getpid(), seconds, interval_ms, A->name);

    int rc, failed = 0;
    uintptr_t ctl = 0, gpu = 0;
    NvHandle client = 0, dev = 0, sub = 0;
    static NV2080_CTRL_CLK_PMUMON_CLK_DOMAINS_GET_SAMPLES_PARAMS clk;
    static NvU32 active[MAX_TICKS];
    unsigned n_active = 0, pstate_seen = 0, ticks = 0, pstate_failed = 0, clk_failed = 0, util_failed = 0;
    NvU64 util_last_ns = 0;
    double util_next = 0;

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

    memset(&clk, 0, sizeof clk);
    double start = now_s();
    for (ticks = 0; ticks < (unsigned)(seconds * 1000 / interval_ms); ticks++) {
        double t = now_s() - start;
        NV2080_CTRL_PERF_GET_CURRENT_PSTATE_PARAMS ps = { 0 };
        NvU32 ps_status = 0, clk_status = 0;
        int prc = rm_ctrl(ctl, client, sub, NV2080_CTRL_CMD_PERF_GET_CURRENT_PSTATE, &ps, sizeof ps, &ps_status);
        int crc = rm_ctrl(ctl, client, sub, NV2080_CTRL_CMD_CLK_PMUMON_CLK_DOMAINS_GET_SAMPLES, &clk, sizeof clk,
                          &clk_status);
        char pstr[32], g[16] = "-", a[16] = "-", d[16] = "-", v[16] = "-";
        int idx = (!prc && !ps_status) ? pstate_index(ps.currPstate) : -1;
        if (prc || ps_status) { snprintf(pstr, sizeof pstr, "rc=%d/status=0x%x", prc, ps_status); pstate_failed++; }
        else if (idx < 0) snprintf(pstr, sizeof pstr, "mask=0x%x", ps.currPstate);
        else { snprintf(pstr, sizeof pstr, "P%d", idx); pstate_seen |= 1u << idx; }
        unsigned ns = 0;
        if (crc || clk_status) { clk_failed++; }
        else {
            ns = clk.super.numSamples;
            if (ns > NV2080_CTRL_CLK_PMUMON_CLK_DOMAINS_SAMPLE_COUNT) ns = NV2080_CTRL_CLK_PMUMON_CLK_DOMAINS_SAMPLE_COUNT;
            if (ns) {
                const NV2080_CTRL_CLK_PMUMON_CLK_DOMAINS_SAMPLE *s = &clk.samples[ns - 1];
                mhz(g, sizeof g, s->gpcClkFreqKHz);
                mhz(a, sizeof a, s->activeGpcClkFreqKHz);
                mhz(d, sizeof d, s->dramClkFreqKHz);
                mhz(v, sizeof v, s->nvdClkFreqKHz);
                for (unsigned k = 0; k < ns && n_active < MAX_TICKS; k++)
                    if (clk.samples[k].activeGpcClkFreqKHz != NV2080_CTRL_CLK_PMUMON_CLK_DOMAINS_SAMPLE_INVALID)
                        active[n_active++] = clk.samples[k].activeGpcClkFreqKHz / 1000u;
            }
        }
        if (crc || clk_status)
            LOG("PERF t=%.3f pstate=%s clk=rc=%d/status=0x%x\n", t, pstr, crc, clk_status);
        else
            LOG("PERF t=%.3f pstate=%s samples=%u gpc_mhz=%s active_gpc_mhz=%s dram_mhz=%s nvd_mhz=%s\n", t, pstr, ns, g,
                a, d, v);
        if (t >= util_next) {
            util_read(ctl, client, sub, t, &util_last_ns, &util_failed);
            util_next = t + 1.0;
        }
        struct timespec delay = { .tv_sec = interval_ms / 1000, .tv_nsec = (interval_ms % 1000) * 1000000L };
        nanosleep(&delay, NULL);
    }
    char seen[96] = "";
    for (int i = 0; i < 16; i++)
        if (pstate_seen & (1u << i)) {
            size_t l = strlen(seen);
            snprintf(seen + l, sizeof seen - l, "%sP%d", l ? "," : "", i);
        }
    if (n_active) {
        qsort(active, n_active, sizeof active[0], cmp_u32);
        LOG("SUMMARY ticks %u pstates %s active_gpc_mhz min %u median %u max %u (n=%u) pstate_failed %u clk_failed %u "
            "util_failed %u\n", ticks, seen[0] ? seen : "-", active[0], active[n_active / 2], active[n_active - 1], n_active,
            pstate_failed, clk_failed, util_failed);
    } else {
        LOG("SUMMARY ticks %u pstates %s active_gpc_mhz - (no PMU clock samples) pstate_failed %u clk_failed %u "
            "util_failed %u\n", ticks, seen[0] ? seen : "-", pstate_failed, clk_failed, util_failed);
    }
    failed = pstate_failed == ticks && clk_failed == ticks;

done:
    if (client) (void)rm_free(ctl, client, client, client);
    if (gpu) (void)A->close(&F, gpu);
    if (ctl) (void)A->close(&F, ctl);
    LOG("K1 PERF %s\n", failed ? "FAIL" : "DONE");
    close(journal);
    return failed ? 1 : 0;
}
#else
int main(void) { fprintf(stderr, "k1perf runs on the Mac only\n"); return 2; }
#endif
