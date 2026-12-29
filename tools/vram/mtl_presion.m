// SPDX-License-Identifier: GPL-3.0-only
// mtl_presion: does a quiet process's private memory survive a full card? Three processes, so each has its own device:
//   victim   ~512 MiB of private buffers and textures with a pattern, times a GPU read of all of it, then stays quiet
//   filler   private buffers in 256 MiB steps, each written by the GPU, up to the free VRAM + 700 MiB at most; keeps
//            writing them for 20 s, then exits
//   parent   (no Metal) drives both and prints NVML's used/free and per-process VRAM, the host's wired memory and the
//            Xid count at each step
// Then the victim times the same read (the first one is the way back), and compares every byte.
// Build and run: tools/vram/presion.sh (it takes the GPU lock). MTL_PRESION_CONTROL=1: no filling, only the quiet time.
// NVGMetal's soft VRAM gate (on in apps) puts what would not fit in system memory before the driver is asked;
// NVG_VRAM_GATE=0 turns it off, so the driver's own pager has to deal with the full card.
#import <Metal/Metal.h>
#import <Foundation/Foundation.h>
#import <IOKit/IOKitLib.h>
#include <dlfcn.h>
#include <libproc.h>
#include <mach/mach.h>
#include <mach/mach_time.h>
#include <mach-o/dyld.h>
#include <signal.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "nvg_device.h"

#define MiB (1ull << 20)
#define NBUF 6
#define NTEX 2
#define RES_BYTES (64 * MiB)          // each buffer, and each 2048x2048 RGBA32Uint texture
#define RES_WORDS (RES_BYTES / 4)
#define STEP_BYTES (256 * MiB)
#define OVER_MIB 700
#define HOLD_S 20
#define MAX_STEPS 40

static double now_ms(void)
{
    static mach_timebase_info_data_t tb;
    if (!tb.denom) mach_timebase_info(&tb);
    return (double)mach_absolute_time() * tb.numer / tb.denom / 1e6;
}
static void say(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void say(const char *fmt, ...)
{
    va_list ap; va_start(ap, fmt); vprintf(fmt, ap); va_end(ap); fflush(stdout);
}

static NSString *const SRC = @
"#include <metal_stdlib>\n"
"using namespace metal;\n"
"static uint pat(uint r, uint i) { return (i * 2654435761u) ^ ((r + 1u) * 0x9E3779B9u) ^ (i >> 11); }\n"
"kernel void fill_buf(device uint *o [[buffer(0)]], constant uint &r [[buffer(1)]], uint i [[thread_position_in_grid]]) { o[i] = pat(r, i); }\n"
"kernel void fill_tex(texture2d<uint, access::write> t [[texture(0)]], constant uint &r [[buffer(1)]], uint2 p [[thread_position_in_grid]]) {\n"
"  uint b = (p.y * 2048u + p.x) * 4u; t.write(uint4(pat(r, b), pat(r, b + 1), pat(r, b + 2), pat(r, b + 3)), p); }\n"
"kernel void sum_buf(const device uint *o [[buffer(0)]], device atomic_uint *s [[buffer(1)]], uint i [[thread_position_in_grid]]) {\n"
"  uint a = 0; for (uint k = 0; k < 16; k++) a += o[i * 16 + k]; atomic_fetch_add_explicit(s, a, memory_order_relaxed); }\n"
"kernel void sum_tex(texture2d<uint, access::read> t [[texture(0)]], device atomic_uint *s [[buffer(1)]], uint2 p [[thread_position_in_grid]]) {\n"
"  uint a = 0; for (uint k = 0; k < 4; k++) { uint4 v = t.read(uint2(p.x * 4 + k, p.y)); a += v.x + v.y + v.z + v.w; }\n"
"  atomic_fetch_add_explicit(s, a, memory_order_relaxed); }\n";

static inline uint32_t pat(uint32_t r, uint32_t i) { return (i * 2654435761u) ^ ((r + 1u) * 0x9E3779B9u) ^ (i >> 11); }

static id<MTLComputePipelineState> pipe_(id<MTLDevice> d, id<MTLLibrary> l, NSString *n)
{
    NSError *e = nil;
    id<MTLComputePipelineState> p = [d newComputePipelineStateWithFunction:[l newFunctionWithName:n] error:&e];
    if (!p) { say("ERR pipeline %s: %s\n", n.UTF8String, e.localizedDescription.UTF8String); exit(1); }
    return p;
}
static int run(id<MTLCommandBuffer> cb, const char *what)
{
    [cb commit]; [cb waitUntilCompleted];
    if (cb.status == MTLCommandBufferStatusCompleted) return 1;
    say("ERR %s: command buffer status %ld %s\n", what, (long)cb.status, cb.error.localizedDescription.UTF8String ?: "");
    return 0;
}

// PRUEBA: NVG_TEST_BUNDLE = un NVGMetal.bundle sin instalar; el dispositivo sale de él
static NSString *bundle_path(void) { return @(getenv("NVG_TEST_BUNDLE") ?: "/Library/GPUBundles/NVGMetal.bundle"); }
static id<MTLDevice> make_device(void)
{
    if (!getenv("NVG_TEST_BUNDLE")) return MTLCreateSystemDefaultDevice();
    NSBundle *b = [NSBundle bundleWithPath:bundle_path()];
    NSError *e = nil;
    if (![b loadAndReturnError:&e]) { say("ERR bundle: %s\n", e.localizedDescription.UTF8String); exit(1); }
    io_service_t s = IOServiceGetMatchingService(MACH_PORT_NULL, IOServiceMatching("NVGAccelerator"));
    id d = [[b.principalClass alloc] performSelector:NSSelectorFromString(@"initWithAcceleratorPort:")
                                          withObject:(__bridge id)(void *)(uintptr_t)s];
    if (!d) { say("ERR no device from the test bundle\n"); exit(1); }
    return d;
}
static struct nvg_device *core_of(id<MTLDevice> d)
{
    SEL s = NSSelectorFromString(@"core");
    return [(NSObject *)d respondsToSelector:s] ? ((struct nvg_device *(*)(id, SEL))[(NSObject *)d methodForSelector:s])(d, s) : NULL;
}
static void *bundle_sym(const char *name)
{
    void *h = dlopen([bundle_path() stringByAppendingString:@"/Contents/MacOS/NVGMetal"].fileSystemRepresentation, RTLD_NOW | RTLD_NOLOAD);
    return h ? dlsym(h, name) : NULL;
}

// what NVGMetal turned on for this process's device (its own caps; the header must be the installed build's)
static void report_caps(id<MTLDevice> d)
{
    SEL s = NSSelectorFromString(@"core");
    const struct nvg_device_caps *(*caps)(const struct nvg_device *) = bundle_sym("nvg_device_caps");
    if (!caps || ![d respondsToSelector:s]) { say("CAPS unreadable\n"); return; }
    struct nvg_device *core = ((struct nvg_device *(*)(id, SEL))[(NSObject *)d methodForSelector:s])(d, s);
    if (!core) { say("CAPS unreadable (no core)\n"); return; }
    const struct nvg_device_caps *c = caps(core);
    say("CAPS pageable=%u memory_budget=%u device_local=%llu MiB NVG_PAGEABLE=%s NVG_RECOVER=%s\n", c->pageable,
        c->memory_budget, (unsigned long long)(c->device_local_bytes / MiB), getenv("NVG_PAGEABLE") ?: "(unset)",
        getenv("NVG_RECOVER") ?: "(unset)");
}

static int victim(void)
{
    id<MTLDevice> d = make_device();
    id<MTLCommandQueue> q = [d newCommandQueue];
    NSError *e = nil;
    id<MTLLibrary> l = [d newLibraryWithSource:SRC options:nil error:&e];
    if (!l) { say("ERR library: %s\n", e.localizedDescription.UTF8String); return 1; }
    id<MTLComputePipelineState> fb = pipe_(d, l, @"fill_buf"), ft = pipe_(d, l, @"fill_tex"),
                                sb = pipe_(d, l, @"sum_buf"), st = pipe_(d, l, @"sum_tex");
    report_caps(d);
    {   // NVG_IO_TRACE: the ioctl diagnostics' line budget, which the loader does not open by itself
        void *a = dlopen("/Library/GPUBundles/NVGMetal.bundle/Contents/MacOS/libnvg_abi.dylib", RTLD_NOW | RTLD_NOLOAD);
        void (*on)(void) = a && getenv("NVG_IO_TRACE") ? dlsym(a, "nvg_ioctl_trace_enable") : NULL;
        if (on) { on(); fprintf(stderr, "MARK IOCTL_TRACE_ON\n"); }
    }
    id<MTLBuffer> bufs[NBUF], __strong *buf = bufs;
    id<MTLBuffer> out = [d newBufferWithLength:4 options:MTLResourceStorageModeShared],
                  staging = [d newBufferWithLength:RES_BYTES options:MTLResourceStorageModeShared];
    id<MTLTexture> texs[NTEX], __strong *tex = texs;
    MTLTextureDescriptor *td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA32Uint
                                                                                  width:2048 height:2048 mipmapped:NO];
    td.storageMode = MTLStorageModePrivate; td.usage = MTLTextureUsageShaderRead | MTLTextureUsageShaderWrite;
    for (int i = 0; i < NBUF; i++) if (!(buf[i] = [d newBufferWithLength:RES_BYTES options:MTLResourceStorageModePrivate])) { say("ERR buffer %d\n", i); return 1; }
    for (int i = 0; i < NTEX; i++) if (!(tex[i] = [d newTextureWithDescriptor:td])) { say("ERR texture %d\n", i); return 1; }
    id<MTLCommandBuffer> cb = [q commandBuffer];
    id<MTLComputeCommandEncoder> ce = [cb computeCommandEncoder];
    for (uint32_t i = 0; i < NBUF; i++) {
        [ce setComputePipelineState:fb]; [ce setBuffer:buf[i] offset:0 atIndex:0]; [ce setBytes:&i length:4 atIndex:1];
        [ce dispatchThreads:MTLSizeMake(RES_WORDS, 1, 1) threadsPerThreadgroup:MTLSizeMake(64, 1, 1)];
    }
    for (int i = 0; i < NTEX; i++) {
        uint32_t r = NBUF + i;
        [ce setComputePipelineState:ft]; [ce setTexture:tex[i] atIndex:0]; [ce setBytes:&r length:4 atIndex:1];
        [ce dispatchThreads:MTLSizeMake(2048, 2048, 1) threadsPerThreadgroup:MTLSizeMake(8, 8, 1)];
    }
    [ce endEncoding];
    if (!run(cb, "fill")) return 1;
    uint32_t want = 0;
    for (uint32_t r = 0; r < NBUF + NTEX; r++) for (uint32_t i = 0; i < RES_WORDS; i++) want += pat(r, i);

    // one pass: the GPU reads every word of every resource; ms of the GPU's own clock and wall
    void (^pass)(const char *) = ^(const char *tag) {
        *(uint32_t *)out.contents = 0;
        double t0 = now_ms(), gpu = 0;
        char each[128] = "";
        for (int r = 0; r < NBUF + NTEX; r++) {   // one command buffer per resource: a resource left in RAM shows alone
            id<MTLCommandBuffer> c = [q commandBuffer];
            id<MTLComputeCommandEncoder> x = [c computeCommandEncoder];
            if (r < NBUF) {
                [x setComputePipelineState:sb]; [x setBuffer:buf[r] offset:0 atIndex:0]; [x setBuffer:out offset:0 atIndex:1];
                [x dispatchThreads:MTLSizeMake(RES_WORDS / 16, 1, 1) threadsPerThreadgroup:MTLSizeMake(64, 1, 1)];
            } else {
                [x setComputePipelineState:st]; [x setTexture:tex[r - NBUF] atIndex:0]; [x setBuffer:out offset:0 atIndex:1];
                [x dispatchThreads:MTLSizeMake(512, 2048, 1) threadsPerThreadgroup:MTLSizeMake(8, 8, 1)];
            }
            [x endEncoding];
            if (!run(c, tag)) exit(1);
            double ms = (c.GPUEndTime - c.GPUStartTime) * 1000;
            gpu += ms;
            snprintf(each + strlen(each), sizeof each - strlen(each), " %.1f", ms);
        }
        say("PASS_MS %s gpu=%.1f wall=%.1f sum=%s each(6buf,2tex)=%s\n", tag, gpu, now_ms() - t0,
            *(uint32_t *)out.contents == want ? "ok" : "WRONG", each);
    };
    // every byte: copy each resource to shared memory and compare with the pattern
    int (^verify)(const char *) = ^int(const char *tag) {
        uint64_t bad = 0, first = 0;
        for (uint32_t r = 0; r < NBUF + NTEX; r++) {
            memset(staging.contents, 0xAB, RES_BYTES);
            id<MTLCommandBuffer> c = [q commandBuffer];
            id<MTLBlitCommandEncoder> b = [c blitCommandEncoder];
            if (r < NBUF) [b copyFromBuffer:buf[r] sourceOffset:0 toBuffer:staging destinationOffset:0 size:RES_BYTES];
            else [b copyFromTexture:tex[r - NBUF] sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0, 0, 0)
                         sourceSize:MTLSizeMake(2048, 2048, 1) toBuffer:staging destinationOffset:0
                destinationBytesPerRow:2048 * 16 destinationBytesPerImage:RES_BYTES];
            [b endEncoding];
            if (!run(c, "verify")) exit(1);
            const uint32_t *p = staging.contents;
            for (uint32_t i = 0; i < RES_WORDS; i++) {
                uint32_t w = pat(r, i);
                if (p[i] != w) for (int k = 0; k < 4; k++) if (((const uint8_t *)&p[i])[k] != ((uint8_t *)&w)[k])
                    if (!bad++) first = (uint64_t)r << 32 | (i * 4u + k);
            }
        }
        say("VERIFY %s bytes=%llu bad=%llu%s\n", tag, (unsigned long long)((NBUF + NTEX) * RES_BYTES), (unsigned long long)bad,
            bad ? [NSString stringWithFormat:@" first=res%llu+%llu", first >> 32, first & 0xffffffff].UTF8String : "");
        return !bad;
    };
    if (!verify("before")) return 1;
    for (int i = 0; i < 3; i++) pass("normal");
    say("READY\n");
    fprintf(stderr, "MARK QUIET\n");
    char line[64];
    for (;;) {
        if (!fgets(line, sizeof line, stdin)) return 1;
        if (!strncmp(line, "WORK", 4)) {   // the victim submits while the card is still full
            fprintf(stderr, "MARK WORK_BEGIN\n");
            pass("full1"); pass("full2"); pass("full3");
            fprintf(stderr, "MARK WORK_END\n");
            say("WORKED\n");
            continue;
        }
        if (strncmp(line, "LOW", 3)) break;
        unsigned (*low)(struct nvg_device *, float) = bundle_sym("nvg_test_set_priority");
        fprintf(stderr, "MARK PRIO_BEGIN\n");
        unsigned lowered = low ? low(core_of(d), 0.0f) : 0;
        fprintf(stderr, "MARK PRIO_END\n");
        say("LOWED %u allocations to 0.0\n", lowered);
    }
    fprintf(stderr, "MARK PASS_BEGIN\n");
    pass("back1"); pass("back2"); pass("back3");
    int ok = verify("after");
    say("DONE\n");
    return !ok;
}

static int filler(void)
{
    id<MTLDevice> d = make_device();
    id<MTLCommandQueue> q = [d newCommandQueue];
    id<MTLBuffer> bs[MAX_STEPS], __strong *b = bs;
    id<MTLBuffer> probe = [d newBufferWithLength:4096 options:MTLResourceStorageModeShared];
    int n = 0;
    say("READY\n");
    int (^touch)(int, uint8_t, double *) = ^int(int i, uint8_t v, double *gpu_ms) {
        id<MTLCommandBuffer> c = [q commandBuffer];
        id<MTLBlitCommandEncoder> x = [c blitCommandEncoder];
        [x fillBuffer:b[i] range:NSMakeRange(0, STEP_BYTES) value:v];
        [x copyFromBuffer:b[i] sourceOffset:STEP_BYTES - 4096 toBuffer:probe destinationOffset:0 size:4096];
        [x endEncoding];
        if (!run(c, "touch")) return 0;
        *gpu_ms = (c.GPUEndTime - c.GPUStartTime) * 1000;
        if (((uint8_t *)probe.contents)[4095] != v) { say("ERR filler step %d reads back wrong\n", i); return 0; }
        return 1;
    };
    char line[64];
    while (fgets(line, sizeof line, stdin)) {
        double ms = 0;
        if (!strncmp(line, "STEP", 4) && n < MAX_STEPS) {
            double t0 = now_ms();
            b[n] = [d newBufferWithLength:STEP_BYTES options:MTLResourceStorageModePrivate];
            if (!b[n]) { say("ERR newBuffer refused at step %d\n", n + 1); continue; }
            if (!touch(n, (uint8_t)(n + 1), &ms)) continue;
            n++;
            say("OK step=%d gpu=%.1f wall=%.1f\n", n, ms, now_ms() - t0);
        } else if (!strncmp(line, "HOLD", 4)) {
            double end = now_ms() + HOLD_S * 1000;
            for (int round = 1; n && now_ms() < end; round++) {
                double lo = 1e12, hi = 0, sum = 0; int slow = 0;
                double t[MAX_STEPS];
                for (int i = 0; i < n; i++) {
                    if (!touch(i, (uint8_t)(round + i), &ms)) goto out;
                    t[i] = ms; sum += ms; if (ms < lo) lo = ms; if (ms > hi) hi = ms;
                    usleep(5000);
                }
                for (int i = 0; i < n; i++) if (t[i] > 3 * lo + 2) slow++;
                say("HOLD round=%d per_256MiB_ms min=%.1f max=%.1f mean=%.1f slow=%d/%d\n", round, lo, hi, sum / n, slow, n);
                usleep(500000);
            }
            say("HELD\n");
        } else if (!strncmp(line, "FREE", 4)) break;
    }
out:
    say("FREED\n");
    return 0;
}

// ---- parent -----------------------------------------------------------------------------------------------------------
typedef void *nvml_dev;
struct nvml_mem { unsigned long long total, free, used; };
struct nvml_proc { unsigned pid; unsigned long long used; unsigned gi, ci; };
static nvml_dev g_dev;
static int (*p_mem)(nvml_dev, struct nvml_mem *);
static int (*p_gfx)(nvml_dev, unsigned *, struct nvml_proc *), (*p_cmp)(nvml_dev, unsigned *, struct nvml_proc *);

static int nvml_open(const char *path)
{
    void *h = dlopen(path, RTLD_NOW);
    if (!h) { say("no NVML: %s\n", dlerror()); return 0; }
    int (*init)(void) = dlsym(h, "nvmlInit_v2");
    int (*get)(unsigned, nvml_dev *) = dlsym(h, "nvmlDeviceGetHandleByIndex_v2");
    p_mem = dlsym(h, "nvmlDeviceGetMemoryInfo");
    p_gfx = dlsym(h, "nvmlDeviceGetGraphicsRunningProcesses_v3");
    p_cmp = dlsym(h, "nvmlDeviceGetComputeRunningProcesses_v3");
    return init && get && p_mem && p_gfx && p_cmp && !init() && !get(0, &g_dev);
}
static long long pid_mib(pid_t pid)
{
    for (int k = 0; k < 2; k++) {
        struct nvml_proc p[256]; unsigned c = 256;
        if ((k ? p_cmp : p_gfx)(g_dev, &c, p)) continue;
        for (unsigned i = 0; i < c; i++) if (p[i].pid == (unsigned)pid) return (long long)(p[i].used / MiB);
    }
    return -1;
}
static unsigned long long wired_mib(void)
{
    vm_statistics64_data_t v; mach_msg_type_number_t n = HOST_VM_INFO64_COUNT;
    if (host_statistics64(mach_host_self(), HOST_VM_INFO64, (host_info64_t)&v, &n)) return 0;
    return (unsigned long long)v.wire_count * vm_kernel_page_size / MiB;
}
static long long xid_count(void)
{
    long long r = -1;
    io_service_t s = IOServiceGetMatchingService(MACH_PORT_NULL, IOServiceMatching("XnuNvgRM"));
    if (!s) return r;
    CFTypeRef x = IORegistryEntryCreateCFProperty(s, CFSTR("xnvg-xid"), kCFAllocatorDefault, 0);
    IOObjectRelease(s);
    if (x && CFGetTypeID(x) == CFDictionaryGetTypeID()) {
        CFTypeRef c = CFDictionaryGetValue(x, CFSTR("count"));
        if (c) CFNumberGetValue(c, kCFNumberSInt64Type, &r);
    }
    if (x) CFRelease(x);
    return r;
}
struct child { pid_t pid; FILE *in, *out; };
static pid_t g_kids[2], g_ws;
static long long g_xid0;

static struct child start(const char *self, const char *role)
{
    int a[2], b[2];
    if (pipe(a) || pipe(b)) exit(1);
    posix_spawn_file_actions_t f; posix_spawn_file_actions_init(&f);
    posix_spawn_file_actions_adddup2(&f, a[0], 0); posix_spawn_file_actions_adddup2(&f, b[1], 1);
    for (int i = 0; i < 2; i++) { posix_spawn_file_actions_addclose(&f, a[i]); posix_spawn_file_actions_addclose(&f, b[i]); }
    char *argv[] = { (char *)self, (char *)role, NULL };
    extern char **environ;
    struct child c = { 0 };
    if (posix_spawn(&c.pid, self, &f, NULL, argv, environ)) exit(1);
    close(a[0]); close(b[1]);
    fcntl(a[1], F_SETFD, FD_CLOEXEC); fcntl(b[0], F_SETFD, FD_CLOEXEC);
    c.in = fdopen(a[1], "w"); c.out = fdopen(b[0], "r");
    return c;
}
static void stop_all(const char *why)
{
    say("STOP: %s\n", why);
    for (int i = 0; i < 2; i++) if (g_kids[i] > 0) kill(g_kids[i], SIGKILL);
    exit(3);
}
static void on_alarm(int s) { (void)s; const char m[] = "STOP: a step did not finish in time (stall)\n";
    write(1, m, sizeof m - 1); for (int i = 0; i < 2; i++) if (g_kids[i] > 0) kill(g_kids[i], SIGKILL); _exit(3); }
static void health(void)
{
    if (xid_count() > g_xid0) stop_all("new Xid");
    char n[64] = "";
    proc_name(g_ws, n, sizeof n);
    if (kill(g_ws, 0) && errno == ESRCH) stop_all("WindowServer is gone");
}
// prints the child's lines until one starts with `until`; 0 on ERR or end of file
static int expect(struct child *c, const char *who, const char *until, int seconds)
{
    char line[512];
    alarm(seconds);
    while (fgets(line, sizeof line, c->out)) {
        say("  %s: %s", who, line);
        if (!strncmp(line, "ERR", 3)) { alarm(0); return 0; }
        if (!strncmp(line, until, strlen(until))) { alarm(0); return 1; }
        health();
    }
    alarm(0);
    return 0;
}
static void sample(const char *tag, pid_t v, pid_t f)
{
    struct nvml_mem m = { 0 };
    p_mem(g_dev, &m);
    say("SAMPLE %-12s used=%llu free=%llu victim=%lld filler=%lld ws=%lld wired=%llu xid=%lld\n", tag, m.used / MiB,
        m.free / MiB, pid_mib(v), f ? pid_mib(f) : -1, pid_mib(g_ws), wired_mib(), xid_count());
}

int main(int argc, char **argv)
{
    setvbuf(stdout, NULL, _IOLBF, 0);
    @autoreleasepool {
        if (argc > 1 && !strcmp(argv[1], "victim")) return victim();
        if (argc > 1 && !strcmp(argv[1], "filler")) return filler();
    }
    if (argc < 3) { fprintf(stderr, "usage: mtl_presion libnvidia-ml.dylib WINDOWSERVER_PID\n"); return 2; }
    if (!nvml_open(argv[1])) return 2;
    g_ws = atoi(argv[2]);
    g_xid0 = xid_count();
    signal(SIGALRM, on_alarm); signal(SIGPIPE, SIG_IGN);
    char self[4096]; uint32_t len = sizeof self;
    _NSGetExecutablePath(self, &len);
    sample("start", 0, 0);
    const char *vp = getenv("MTL_PRESION_VPRIO"), *fp = getenv("MTL_PRESION_FPRIO"), *fg = getenv("MTL_PRESION_FGATE");
    const char *low = getenv("MTL_PRESION_LOW");   // before | after: the victim lowers itself once quiet, before or after the filling
    say("CONFIG victim_prio=%s filler_prio=%s filler_gate=%s low=%s bundle=%s\n", vp ?: "-", fp ?: "-", fg ?: "-", low ?: "-",
        bundle_path().UTF8String);
    if (vp) setenv("NVG_TEST_PRIO", vp, 1);
    if (getenv("MTL_PRESION_VSLOW")) setenv("NVG_SLOW_US", "1", 1);   // the victim's own ioctls, on stderr
    struct child v = start(self, "victim");
    unsetenv("NVG_SLOW_US");
    unsetenv("NVG_TEST_PRIO");
    g_kids[0] = v.pid;
    if (!expect(&v, "victim", "READY", 90)) stop_all("victim failed");
    sample("victim", v.pid, 0);
    if (fp) setenv("NVG_TEST_PRIO", fp, 1);
    if (fg) setenv("NVG_VRAM_GATE", fg, 1);
    if (low && !strcmp(low, "before")) {
        fputs("LOW\n", v.in); fflush(v.in);
        if (!expect(&v, "victim", "LOWED", 30)) stop_all("victim could not lower");
        sleep(3);
        sample("lowered", v.pid, 0);
    }
    struct child f = start(self, "filler");
    g_kids[1] = f.pid;
    if (!expect(&f, "filler", "READY", 60)) stop_all("filler failed");
    struct nvml_mem m = { 0 };
    p_mem(g_dev, &m);
    int steps = (int)((m.free + OVER_MIB * MiB) / STEP_BYTES);
    if (steps > MAX_STEPS) steps = MAX_STEPS;
    const int control = getenv("MTL_PRESION_CONTROL") != NULL;   // no filling, the same quiet time: what idle alone costs
    if (control) steps = 0;
    say("PLAN free=%llu MiB, %d steps of 256 MiB (%d MiB, %lld over the free VRAM)\n", m.free / MiB, steps, steps * 256,
        steps * 256ll - (long long)(m.free / MiB));
    int done = 0;
    for (; done < steps; done++) {
        fputs("STEP\n", f.in); fflush(f.in);
        if (!expect(&f, "filler", "OK", 15)) break;
        health();
        char tag[24]; snprintf(tag, sizeof tag, "step%d", done + 1);
        sample(tag, v.pid, f.pid);
    }
    say("FILLED %d of %d steps\n", done, steps);
    if (low && !strcmp(low, "after")) {
        fputs("LOW\n", v.in); fflush(v.in);
        if (!expect(&v, "victim", "LOWED", 30)) stop_all("victim could not lower");
        sleep(3);
        sample("lowered", v.pid, f.pid);
        for (int k = 0; k < 4 && done + k < MAX_STEPS && !control; k++) {   // fresh demand once the victim is low
            fputs("STEP\n", f.in); fflush(f.in);
            if (!expect(&f, "filler", "OK", 15)) break;
            char tag[24]; snprintf(tag, sizeof tag, "extra%d", k + 1);
            sample(tag, v.pid, f.pid);
        }
    }
    if (getenv("MTL_PRESION_WORK")) {
        fputs("WORK\n", v.in); fflush(v.in);
        if (!expect(&v, "victim", "WORKED", 90)) stop_all("victim could not work");
        sample("worked", v.pid, f.pid);
    }
    if (control) sleep(HOLD_S);
    fputs("HOLD\n", f.in); fflush(f.in);
    if (!expect(&f, "filler", "HELD", HOLD_S + 30)) say("hold ended early\n");
    health();
    sample("held", v.pid, f.pid);
    fputs("FREE\n", f.in); fflush(f.in);
    expect(&f, "filler", "FREED", 30);
    int st = 0;
    alarm(30); waitpid(f.pid, &st, 0); alarm(0);
    g_kids[1] = 0;
    sleep(2);
    sample("freed", v.pid, 0);
    fputs("GO\n", v.in); fflush(v.in);
    int ok = expect(&v, "victim", "DONE", 90);
    sample("after", v.pid, 0);
    alarm(30); waitpid(v.pid, &st, 0); alarm(0);
    g_kids[0] = 0;
    health();
    ok = ok && WIFEXITED(st) && !WEXITSTATUS(st) && xid_count() == g_xid0;
    say("RESULT %s\n", ok ? "PASS" : "FAIL");
    return !ok;
}
