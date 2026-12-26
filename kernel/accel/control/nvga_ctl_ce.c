/* SPDX-License-Identifier: GPL-3.0-only
 *
 * nvga_ctl ce [MiB]: the A4 copy-engine check of NVGAControl on the card (K1 boot with nvga=1), run as root. Default
 * 40 MiB: five 8 MiB staging chunks, three BAR1 windows. NVGAControl's SELFTEST_CE (nvga_selftest.h) brings up NVGA's
 * copy-engine channel, checks the semaphore-surface callback from the CPU, then copies `MiB` both ways through BAR1 and
 * through the copy engine, each read checked against what the other path wrote. Prints the RM's own statuses, the
 * times and the throughput, and how every wait ended (callback or poll): the data NVGA_CAP_HOLDS is decided on.
 */
#include <IOKit/IOKitLib.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "nvga_abi.h"
#include "nvga_selftest.h"

int nvga_ctl_ce(int argc, char **argv);

static int ce_failed;
static void ce_step(const char *what, int ok, const char *fmt, ...) __attribute__((format(printf, 3, 4)));
static void ce_step(const char *what, int ok, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    printf("%-5s %-36s ", ok ? "PASS" : "FAIL", what);
    vprintf(fmt, ap);
    printf("\n");
    va_end(ap);
    if (!ok)
        ce_failed++;
}

static double gbps(uint64_t mib, uint64_t ns) { return ns ? (double) (mib << 20) / (double) ns : 0.0; }

static const char *state_name(uint32_t s)
{
    return s == 1 ? "listo" : s == 2 ? "no disponible" : s == 3 ? "roto (BAR1 desde entonces)" : "apagado";
}

int nvga_ctl_ce(int argc, char **argv)
{
    uint32_t mib = argc > 2 ? (uint32_t) strtoul(argv[2], NULL, 0) : 40;
    if (mib == 0 || mib > NVGA_SELFTEST_MAX_MIB) {
        fprintf(stderr, "usage: nvga_ctl ce [MiB]   (1..%u)\n", NVGA_SELFTEST_MAX_MIB);
        return 2;
    }
    io_service_t s = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching(NVGA_CTL_SERVICE));
    io_connect_t c = 0;
    kern_return_t kr = s ? IOServiceOpen(s, mach_task_self(), NVGA_UC_CONTROL, &c) : KERN_FAILURE;
    if (s)
        IOObjectRelease(s);
    if (kr != KERN_SUCCESS) {
        printf("FAIL  NVGAControl no está (¿arranque K1 con nvga=1?, ¿root?) 0x%x\n", kr);
        return 1;
    }
    struct nvga_selftest_ce t;
    memset(&t, 0, sizeof t);
    t.version = NVGA_SELFTEST_CE_VERSION, t.mib = mib;
    size_t n = sizeof t;
    kr = IOConnectCallStructMethod(c, NVGA_SEL_SELFTEST_CE, &t, sizeof t, &t, &n);
    IOServiceClose(c);
    ce_step("SELFTEST_CE llamado", kr == KERN_SUCCESS, "kr 0x%x", kr);
    if (kr != KERN_SUCCESS)
        return 1;
    ce_step("RM de NVGA abierto", t.open_status == 0, "status 0x%x", t.open_status);
    if (t.open_status)
        return 1;
    ce_step("canal del copy engine", t.ce_status == 0 && t.state == 1, "status 0x%x, %s, paso %u (0x%x), %.2f ms",
            t.ce_status, state_name(t.state), t.init_step, t.init_status, t.init_ns / 1e6);
    printf("      host 0x%04x, CE 0x%04x, engine 0x%x, classEngineID 0x%x, staging 2 x %llu MiB\n", t.host_class,
           t.ce_class, t.engine, t.class_engine_id, (unsigned long long) (t.stage_bytes >> 20));
    ce_step("callback del semáforo (SET_VALUE)", t.callback_status == 0, "status 0x%x, %.1f us, canal %s",
            t.callback_status, t.callback_ns / 1e3, t.bound ? "enlazado" : "sin enlazar (esperas por sondeo)");
    ce_step("VRAM", t.alloc_status == 0, "status 0x%x, %u MiB", t.alloc_status, mib);
    if (t.alloc_status)
        return 1;
    ce_step("BAR1 page-on", t.bar1_on_status == 0, "status 0x%x, %.3f GB/s", t.bar1_on_status, gbps(mib, t.bar1_on_ns));
    ce_step("BAR1 page-off", t.bar1_off_status == 0, "status 0x%x, %.3f GB/s", t.bar1_off_status, gbps(mib, t.bar1_off_ns));
    ce_step("BAR1 ida y vuelta idéntico", t.compare_bar1 == 1, "%s", "");
    ce_step("CE page-off (lee lo de BAR1)", t.ce_off_status == 0 && t.compare_ce_read == 1, "status 0x%x, %.3f GB/s, %s",
            t.ce_off_status, gbps(mib, t.ce_off_ns), t.compare_ce_read ? "idéntico" : "DISTINTO");
    ce_step("CE page-on (BAR1 lo relee)", t.ce_on_status == 0 && t.compare_ce_write == 1, "status 0x%x, %.3f GB/s, %s",
            t.ce_on_status, gbps(mib, t.ce_on_ns), t.compare_ce_write ? "idéntico" : "DISTINTO");
    if (!t.compare_bar1 || !t.compare_ce_read || !t.compare_ce_write)
        printf("      primera diferencia en el byte 0x%llx\n", (unsigned long long) t.first_mismatch);
    if (t.ce_off_ns && t.bar1_off_ns)
        printf("      page-off: CE %.1fx BAR1; page-on: CE %.1fx BAR1\n", (double) t.bar1_off_ns / (double) t.ce_off_ns,
               t.ce_on_ns ? (double) t.bar1_on_ns / (double) t.ce_on_ns : 0.0);
    printf("      envíos %llu, vaciados %llu, esperas %llu: callback %llu, sondeo %llu, ya alcanzado %llu, timeout %llu, "
           "registro fallido %llu, huérfanos %llu\n",
           (unsigned long long) t.submits, (unsigned long long) t.drains, (unsigned long long) t.waits,
           (unsigned long long) t.wake_callback, (unsigned long long) t.wake_poll, (unsigned long long) t.already,
           (unsigned long long) t.timeouts, (unsigned long long) t.register_failed, (unsigned long long) t.orphans);
    ce_step("esperas sin timeout", t.timeouts == 0, "%llu", (unsigned long long) t.timeouts);
    printf("%s: %d pasos fallidos\n", ce_failed ? "FAIL" : "PASS", ce_failed);
    return ce_failed ? 1 : 0;
}
