// SPDX-License-Identifier: GPL-3.0-only
// bench_eventos: latencia y CPU de esperar a la GPU de cuatro maneras, con command buffers vacíos y con uno pequeño:
// waitUntilCompleted, addCompletedHandler, MTLSharedEvent con notifyListener y sondeo de signaledValue.
// Mide lo que NVG_DONE_SPIN_US (el giro corto antes de dormir) decide: lánzalo también con NVG_DONE_SPIN_US=0 para comparar.
// uso: bench_eventos [iteraciones]     (por defecto 2000)
#import <Metal/Metal.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/resource.h>
#include <time.h>

static double us(void) { return clock_gettime_nsec_np(CLOCK_UPTIME_RAW) / 1e3; }
static double cpu_us(void) { struct rusage r; getrusage(RUSAGE_SELF, &r);
    return (r.ru_utime.tv_sec + r.ru_stime.tv_sec) * 1e6 + r.ru_utime.tv_usec + r.ru_stime.tv_usec; }
static int cmp(const void *a, const void *b) { double x = *(const double *)a, y = *(const double *)b; return x < y ? -1 : x > y; }
static void report(const char *name, double *v, int n, double cpu, double wall)
{
    qsort(v, (size_t)n, sizeof *v, cmp);
    printf("%-24s mediana %7.1f us  p99 %7.1f us  CPU %5.1f %% del tiempo\n", name, v[n / 2], v[n * 99 / 100], 100.0 * cpu / wall);
}
int main(int argc, char **argv)
{
    @autoreleasepool {
        const int n = argc > 1 ? atoi(argv[1]) : 2000;
        id<MTLDevice> d = MTLCreateSystemDefaultDevice();
        if (!d) { printf("bench_eventos: no hay dispositivo Metal\n"); return 2; }
        id<MTLCommandQueue> q = [d newCommandQueue];
        id<MTLBuffer> b = [d newBufferWithLength:1 << 20 options:MTLResourceStorageModePrivate];
        double *v = calloc((size_t)n, sizeof *v);
        dispatch_queue_t lq = dispatch_queue_create("nvg.bench.listener", NULL);
        MTLSharedEventListener *ln = [[MTLSharedEventListener alloc] initWithDispatchQueue:lq];
        id<MTLSharedEvent> ev = [d newSharedEvent];
        __block uint64_t val = 0;
        for (int work = 0; work < 2; work++) {
            for (int mode = 0; mode < 4; mode++) {
                double c0 = cpu_us(), w0 = us();
                for (int i = 0; i < n; i++) {
                    id<MTLCommandBuffer> cb = [q commandBuffer];
                    if (work) { id<MTLBlitCommandEncoder> e = [cb blitCommandEncoder]; [e fillBuffer:b range:NSMakeRange(0, b.length) value:(uint8_t)i]; [e endEncoding]; }
                    dispatch_semaphore_t s = dispatch_semaphore_create(0);
                    if (mode == 1) [cb addCompletedHandler:^(id<MTLCommandBuffer> c) { (void)c; dispatch_semaphore_signal(s); }];
                    if (mode >= 2) { val++; [cb encodeSignalEvent:ev value:val]; }
                    if (mode == 2) [ev notifyListener:ln atValue:val block:^(id<MTLSharedEvent> e, uint64_t x) { (void)e; (void)x; dispatch_semaphore_signal(s); }];
                    double t = us();
                    [cb commit];
                    if (mode == 0) [cb waitUntilCompleted];
                    else if (mode == 3) while (ev.signaledValue < val) { }
                    else dispatch_semaphore_wait(s, DISPATCH_TIME_FOREVER);
                    v[i] = us() - t;
                    if (cb.status == MTLCommandBufferStatusError) { printf("FAIL: %s\n", cb.error.localizedDescription.UTF8String); return 1; }
                }
                static const char *names[] = { "waitUntilCompleted", "addCompletedHandler", "evento + listener", "sondeo signaledValue" };
                char label[64]; snprintf(label, sizeof label, "%s%s", names[mode], work ? " (1 MiB)" : "");
                report(label, v, n, cpu_us() - c0, us() - w0);
            }
        }
        /* M31: a wait well past 1 ms must sleep, not spin: 50 command buffers of about 10-20 ms of fills (8 x 256 MiB),
         * CPU time over wall time while the thread waits in waitUntilCompleted and in the completion handler */
        {
            id<MTLBuffer> big = [d newBufferWithLength:256u << 20 options:MTLResourceStorageModePrivate];
            for (int mode = 0; mode < 2; mode++) {
                const int m = 50; double gpu = 0, c0 = cpu_us(), w0 = us();
                for (int i = 0; i < m; i++) {
                    id<MTLCommandBuffer> cb = [q commandBuffer];
                    id<MTLBlitCommandEncoder> e = [cb blitCommandEncoder];
                    for (int k = 0; k < 8; k++) [e fillBuffer:big range:NSMakeRange(0, big.length) value:(uint8_t)(i + k)];
                    [e endEncoding];
                    dispatch_semaphore_t s = dispatch_semaphore_create(0);
                    if (mode) [cb addCompletedHandler:^(id<MTLCommandBuffer> c) { (void)c; dispatch_semaphore_signal(s); }];
                    [cb commit];
                    if (mode) dispatch_semaphore_wait(s, DISPATCH_TIME_FOREVER); else [cb waitUntilCompleted];
                    if (cb.status == MTLCommandBufferStatusError) { printf("FAIL: %s\n", cb.error.localizedDescription.UTF8String); return 1; }
                    gpu += (cb.GPUEndTime - cb.GPUStartTime) * 1e3;
                }
                const double wall = us() - w0, cpu = cpu_us() - c0;
                printf("espera larga %-19s GPU %.1f ms por CB, CPU %.1f %% del tiempo (M31: < 10 %% = duerme)\n",
                       mode ? "addCompletedHandler" : "waitUntilCompleted", gpu / m, 100.0 * cpu / wall);
            }
        }
        const char *spin = getenv("NVG_DONE_SPIN_US");
        printf("NVG_DONE_SPIN_US=%s\nBENCH_EVENTOS PASS\n", spin ? spin : "(por defecto)");
    }
    return 0;
}
