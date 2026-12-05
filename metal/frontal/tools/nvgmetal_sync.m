/* SPDX-License-Identifier: Apache-2.0 */
/* nvgmetal_sync BUNDLE [SERVICE]: the GPU probe of NVGMetal's package "sincronización", as a Metal application sees
 * the device. Loads NVGMetal.bundle by path (nothing installed), makes NVGMTLDevice on the accelerator service SERVICE
 * (default NVGAccelerator) and checks through public Metal calls only, with blit work (no shaders: it does not depend
 * on any pipeline layout):
 *   events    a wait committed before its signal on another queue: held, the other queue goes, the data arrives
 *   mid-wait  the commands before encodeWaitForEvent run while it waits for the host (shared event)
 *   host      waitUntilSignaledValue (timeout and reached), notifyListener, Metal's growing value
 *   fences    updateFence / waitForFence between blit encoders
 *   times     kernelStart/End and GPUStart/End: ordered, inside commit..completion, monotonic along one queue
 *   samples   sampleTimestamps: both clocks advance (the ratio is printed)
 *   counters  the "timestamp" set: blit-boundary samples, resolveCounters on the GPU and resolveCounterRange on the CPU
 *   handles   newSharedEventHandle: reported (NVGMetal refuses it until Apple's encoding and the kernel transfer exist)
 * Last line: NVGMETAL_SYNC PASS n/n, or FAIL with what failed. GPU work: run only in a GPU window. */
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <IOKit/IOKitLib.h>
#import <QuartzCore/QuartzCore.h>

static int checks, failed;
static void check(int ok, NSString *what)
{
    checks++;
    if (!ok) { failed++; printf("FAIL %s\n", what.UTF8String); }
}
static void sleep_ms(int ms) { usleep((useconds_t)ms * 1000); }
static uint32_t word(id<MTLBuffer> b, NSUInteger i) { return __atomic_load_n(&((volatile uint32_t *)b.contents)[i], __ATOMIC_ACQUIRE); }

static void events(id<MTLDevice> d, id<MTLCommandQueue> q1, id<MTLCommandQueue> q2)
{
    const NSUInteger N = 16u << 20;
    id<MTLBuffer> x = [d newBufferWithLength:N options:MTLResourceStorageModeShared];
    id<MTLBuffer> y = [d newBufferWithLength:N options:MTLResourceStorageModeShared];
    id<MTLEvent> e = [d newEvent];
    check(e != nil, @"newEvent");
    if (!e || !x || !y) return;
    /* 1. B waits for E=1 on q2 and copies; A fills on q1 and signals. B is committed first. */
    id<MTLCommandBuffer> b = [q2 commandBuffer];
    [b encodeWaitForEvent:e value:1];
    id<MTLBlitCommandEncoder> be = [b blitCommandEncoder];
    [be copyFromBuffer:x sourceOffset:0 toBuffer:y destinationOffset:0 size:N];
    [be endEncoding];
    [b commit];
    sleep_ms(20);
    check(b.status == MTLCommandBufferStatusCommitted, [NSString stringWithFormat:@"events: B not held (status %ld)", (long)b.status]);
    id<MTLCommandBuffer> o = [q1 commandBuffer];
    [o commit];
    [o waitUntilCompleted];
    check(o.status == MTLCommandBufferStatusCompleted, @"events: another queue stopped by the hold");
    id<MTLCommandBuffer> a = [q1 commandBuffer];
    id<MTLBlitCommandEncoder> ae = [a blitCommandEncoder];
    [ae fillBuffer:x range:NSMakeRange(0, N) value:0x5a];
    [ae endEncoding];
    [a encodeSignalEvent:e value:1];
    [a commit];
    [b waitUntilCompleted];
    check(a.status == MTLCommandBufferStatusCompleted && b.status == MTLCommandBufferStatusCompleted, @"events: A and B complete");
    check(word(y, 0) == 0x5a5a5a5au && word(y, N / 4 - 1) == 0x5a5a5a5au,
          [NSString stringWithFormat:@"events: y = %08x", word(y, 0)]);
    printf("events   held %s, data %08x\n", b.status == MTLCommandBufferStatusCompleted ? "then released" : "?", word(y, 0));

    /* 2. a wait in the middle, released by the host */
    id<MTLSharedEvent> s = [d newSharedEvent];
    check(s != nil && s.signaledValue == 0, @"newSharedEvent starts at 0");
    if (!s) return;
    id<MTLCommandBuffer> c = [q1 commandBuffer];
    id<MTLBlitCommandEncoder> c1 = [c blitCommandEncoder];
    [c1 fillBuffer:x range:NSMakeRange(0, N) value:0x11];
    [c1 endEncoding];
    [c encodeWaitForEvent:s value:5];
    id<MTLBlitCommandEncoder> c2 = [c blitCommandEncoder];
    [c2 copyFromBuffer:x sourceOffset:0 toBuffer:y destinationOffset:0 size:N];
    [c2 endEncoding];
    [c commit];
    int ran = 0;
    for (int i = 0; i < 2000 && !ran; i++) { ran = word(x, N / 4 - 1) == 0x11111111u; if (!ran) sleep_ms(1); }
    check(ran && c.status == MTLCommandBufferStatusCommitted && word(y, 0) == 0x5a5a5a5au,
          @"mid-wait: the fill before the wait did not run, or the copy after it did");
    printf("mid-wait fill before the wait ran %s; copy after it waiting %s\n", ran ? "yes" : "no", word(y, 0) == 0x5a5a5a5au ? "yes" : "no");
    check(![s waitUntilSignaledValue:5 timeoutMS:5], @"host: waitUntilSignaledValue did not time out");
    dispatch_semaphore_t noted = dispatch_semaphore_create(0);
    __block uint64_t noted_value = 0;
    MTLSharedEventListener *L = [[MTLSharedEventListener alloc] initWithDispatchQueue:dispatch_queue_create("nvgmetal_sync", NULL)];
    [s notifyListener:L atValue:5 block:^(id<MTLSharedEvent> ev, uint64_t v) { (void)ev; noted_value = v; dispatch_semaphore_signal(noted); }];
    s.signaledValue = 5;
    [c waitUntilCompleted];
    check(c.status == MTLCommandBufferStatusCompleted && word(y, 0) == 0x11111111u, @"mid-wait: not released by the host");
    check([s waitUntilSignaledValue:5 timeoutMS:1000], @"host: waitUntilSignaledValue 5");
    check(!dispatch_semaphore_wait(noted, dispatch_time(DISPATCH_TIME_NOW, 2 * NSEC_PER_SEC)) && noted_value >= 5,
          @"host: notifyListener did not run");
    /* Metal's growing value */
    s.signaledValue = 4;
    check(s.signaledValue == 5, @"host: a smaller value changed the event");
    id<MTLCommandBuffer> lo = [q2 commandBuffer];
    [lo encodeSignalEvent:s value:2];
    [lo commit];
    [lo waitUntilCompleted];
    check(lo.status == MTLCommandBufferStatusCompleted && s.signaledValue == 5, @"host: a smaller GPU signal changed the event");
    printf("host     wait/timeout/notify ok, value %llu\n", (unsigned long long)s.signaledValue);
    MTLSharedEventHandle *h = [s newSharedEventHandle];
    printf("handles  newSharedEventHandle: %s\n", h ? "made" : "nil (refused by NVGMetal, see its log line)");
}

static void fences(id<MTLDevice> d, id<MTLCommandQueue> q)
{
    id<MTLBuffer> x = [d newBufferWithLength:1 << 20 options:MTLResourceStorageModeShared];
    id<MTLBuffer> y = [d newBufferWithLength:1 << 20 options:MTLResourceStorageModeShared];
    id<MTLFence> f = [d newFence];
    id<MTLCommandBuffer> c = [q commandBuffer];
    id<MTLBlitCommandEncoder> e1 = [c blitCommandEncoder];
    [e1 fillBuffer:x range:NSMakeRange(0, 1 << 20) value:0x44];
    [e1 updateFence:f];
    [e1 endEncoding];
    id<MTLBlitCommandEncoder> e2 = [c blitCommandEncoder];
    [e2 waitForFence:f];
    [e2 copyFromBuffer:x sourceOffset:0 toBuffer:y destinationOffset:0 size:1 << 20];
    [e2 endEncoding];
    [c commit];
    [c waitUntilCompleted];
    check(c.status == MTLCommandBufferStatusCompleted && word(y, (1 << 18) - 1) == 0x44444444u, @"fences: fenced copy");
    printf("fences   %s\n", word(y, 0) == 0x44444444u ? "ok" : "wrong data");
}

static void times(id<MTLDevice> d, id<MTLCommandQueue> q)
{
    const NSUInteger N = 64u << 20;
    id<MTLBuffer> x = [d newBufferWithLength:N options:MTLResourceStorageModePrivate];
    double prev_end = 0;
    for (int i = 0; i < 4; i++) {
        double before = CACurrentMediaTime();
        id<MTLCommandBuffer> c = [q commandBuffer];
        id<MTLBlitCommandEncoder> e = [c blitCommandEncoder];
        [e fillBuffer:x range:NSMakeRange(0, N) value:(uint8_t)i];
        [e endEncoding];
        [c commit];
        [c waitUntilCompleted];
        double after = CACurrentMediaTime();
        double ks = c.kernelStartTime, ke = c.kernelEndTime, gs = c.GPUStartTime, ge = c.GPUEndTime;
        printf("times    #%d kernel %.6f..%.6f (%.1f us) GPU %.6f..%.6f (%.1f us) host %.6f..%.6f\n", i, ks, ke, (ke - ks) * 1e6,
               gs, ge, (ge - gs) * 1e6, before, after);
        check(before <= ks && ks <= ke && ke <= after, @"times: kernel times outside commit..completion");
        check(gs > 0 && gs <= ge, @"times: GPU times missing or reversed");
        check(gs >= ks - 1e-4 && ge <= after + 1e-4, @"times: GPU times outside submit..completion (100 us slack)");
        check(gs >= prev_end - 1e-4, @"times: not monotonic along one queue");
        prev_end = ge;
    }
    MTLTimestamp c0 = 0, g0 = 0, c1 = 0, g1 = 0;
    [d sampleTimestamps:&c0 gpuTimestamp:&g0];
    sleep_ms(10);
    [d sampleTimestamps:&c1 gpuTimestamp:&g1];
    printf("samples  cpu +%llu ns, gpu +%llu ticks (ratio %.4f)\n", (unsigned long long)(c1 - c0), (unsigned long long)(g1 - g0),
           c1 > c0 ? (double)(g1 - g0) / (double)(c1 - c0) : 0.0);
    check(c1 > c0 && g1 > g0, @"samples: a clock did not advance");
}

static void counters(id<MTLDevice> d, id<MTLCommandQueue> q)
{
    id<MTLCounterSet> ts = nil;
    for (id<MTLCounterSet> s in d.counterSets) if ([s.name isEqualToString:MTLCommonCounterSetTimestamp]) ts = s;
    printf("counters sets %lu, timestamp %s, dispatch %d blit %d draw %d stage %d\n", (unsigned long)d.counterSets.count,
           ts ? "yes" : "no", [d supportsCounterSampling:MTLCounterSamplingPointAtDispatchBoundary],
           [d supportsCounterSampling:MTLCounterSamplingPointAtBlitBoundary], [d supportsCounterSampling:MTLCounterSamplingPointAtDrawBoundary],
           [d supportsCounterSampling:MTLCounterSamplingPointAtStageBoundary]);
    check(ts != nil, @"counters: no timestamp set");
    if (!ts) return;
    MTLCounterSampleBufferDescriptor *sd = [MTLCounterSampleBufferDescriptor new];
    sd.counterSet = ts; sd.sampleCount = 4; sd.storageMode = MTLStorageModeShared;
    NSError *err = nil;
    id<MTLCounterSampleBuffer> sb = [d newCounterSampleBufferWithDescriptor:sd error:&err];
    check(sb != nil, [NSString stringWithFormat:@"counters: sample buffer: %@", err.localizedDescription]);
    if (!sb) return;
    id<MTLBuffer> x = [d newBufferWithLength:32u << 20 options:MTLResourceStorageModePrivate];
    id<MTLBuffer> r = [d newBufferWithLength:64 options:MTLResourceStorageModeShared];
    id<MTLCommandBuffer> c = [q commandBuffer];
    id<MTLBlitCommandEncoder> e = [c blitCommandEncoder];
    [e sampleCountersInBuffer:sb atSampleIndex:0 withBarrier:YES];
    [e fillBuffer:x range:NSMakeRange(0, 32u << 20) value:1];
    [e sampleCountersInBuffer:sb atSampleIndex:1 withBarrier:YES];
    [e endEncoding];
    id<MTLBlitCommandEncoder> e2 = [c blitCommandEncoder];
    [e2 resolveCounters:sb inRange:NSMakeRange(0, 4) destinationBuffer:r destinationOffset:0];
    [e2 endEncoding];
    [c commit];
    [c waitUntilCompleted];
    check(c.status == MTLCommandBufferStatusCompleted, [NSString stringWithFormat:@"counters: status %ld %@", (long)c.status,
                                                        c.error.localizedDescription ?: @""]);
    const uint64_t *g = r.contents;
    NSData *cpu = [sb resolveCounterRange:NSMakeRange(0, 4)];
    const uint64_t *v = cpu.bytes;
    printf("counters GPU %llu %llu %llx %llx, CPU %llu %llu, fill %.1f us (ticks)\n", (unsigned long long)g[0], (unsigned long long)g[1],
           (unsigned long long)g[2], (unsigned long long)g[3], v ? (unsigned long long)v[0] : 0, v ? (unsigned long long)v[1] : 0,
           (double)(g[1] - g[0]) * 1e-3);
    check(g[0] != MTLCounterErrorValue && g[1] != MTLCounterErrorValue && g[0] < g[1], @"counters: samples 0 < 1 on the GPU");
    check(g[2] == MTLCounterErrorValue && g[3] == MTLCounterErrorValue, @"counters: samples never taken are not the error value");
    check(v && v[0] == g[0] && v[1] == g[1] && v[2] == MTLCounterErrorValue, @"counters: CPU resolve differs from the GPU's");
}

int main(int argc, char **argv)
{
    @autoreleasepool {
        if (argc < 2) { fprintf(stderr, "usage: %s NVGMetal.bundle [service]\n", argv[0]); return 2; }
        const char *svc_name = argc > 2 ? argv[2] : "NVGAccelerator";
        NSBundle *b = [NSBundle bundleWithPath:@(argv[1])];
        NSError *err = nil;
        if (!b || ![b loadAndReturnError:&err]) { printf("NVGMETAL_SYNC FAIL bundle: %s\n", err.localizedDescription.UTF8String); return 1; }
        Class cls = b.principalClass;
        io_service_t svc = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching(svc_name));
        if (!svc) { printf("NVGMETAL_SYNC FAIL no %s service\n", svc_name); return 1; }
        id<MTLDevice> d = [[cls alloc] performSelector:@selector(initWithAcceleratorPort:) withObject:(__bridge id)(void *)(uintptr_t)svc];
        IOObjectRelease(svc);
        if (!d) { printf("NVGMETAL_SYNC FAIL NVGMTLDevice refused (see the NVGMetal lines of the log)\n"); return 1; }
        printf("device %s on %s\n", d.name.UTF8String, svc_name);
        id<MTLCommandQueue> q1 = [d newCommandQueue], q2 = [d newCommandQueue];
        events(d, q1, q2);
        fences(d, q1);
        times(d, q1);
        counters(d, q2);
        printf("NVGMETAL_SYNC %s %d/%d\n", failed ? "FAIL" : "PASS", checks - failed, checks);
        return failed ? 1 : 0;
    }
}
