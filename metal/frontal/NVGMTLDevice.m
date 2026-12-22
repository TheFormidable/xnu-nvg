/* SPDX-License-Identifier: Apache-2.0 */
/* NVGMTLDevice: the MTLDevice of NVGMetal (NVGMetal.h). Metal creates it with -initWithAcceleratorPort:; the
 * selectors here are MetalTest's census contract for the device (spec/spi-census.md §2-§3) that M3 covers: limits,
 * buffers, queues, libraries and compute pipelines. Each package of the parallel build answers its own selectors in its
 * own file (NVGMTLTextures.m, NVGMTLRender.m, NVGMTLSync.m, NVGMTLPresent.m, NVGMTLArguments.m: categories of the
 * same classes); this file and the shared headers belong to the integrator. */
#import "NVGMTLInternal.h"
#import "NVGMTLArguments.h"
#import "NVGMTLPipelineCache.h"
#include "nvg_facade_flush.h"
#include <stdatomic.h>
#import <objc/message.h>
#import <objc/runtime.h>
#import <IOKit/IOKitLib.h>
#include <dlfcn.h>
#include <stdarg.h>
#include "../../include/nvg_log.h"
#include <unistd.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <time.h>
#include <pthread.h>
#include "nvg_frontal.h"
#include "nvg_shader_cache.h"
#include "builtin/nvg_vis_sum_air.h"
#include "builtin/nvg_icb_gather_air.h"

void NVGMTLLog(const char *fmt, ...)
{
    char t[1280];
    va_list a; va_start(a, fmt); vsnprintf(t, sizeof t, fmt, a); va_end(a);
    nvg_log("NVGMetal: %s", t);
}

void NVGMTLLogOnce(const char *what, NSString *detail)
{
    static NSMutableSet<NSString *> *seen;
    static dispatch_once_t once;
    dispatch_once(&once, ^{ seen = [NSMutableSet new]; });
    NSString *k = @(what);
    BOOL first;
    @synchronized (seen) { first = ![seen containsObject:k]; if (first) [seen addObject:k]; }
    if (first) NVGMTLLog("%s%s%s", what, detail ? ": " : "", detail ? detail.UTF8String : "");
}

NSError *NVGMTLError(NSInteger code, NSString *fmt, ...)
{
    va_list a; va_start(a, fmt);
    NSString *s = [[NSString alloc] initWithFormat:fmt arguments:a];
    va_end(a);
    NVGMTLLog("%s", s.UTF8String);
    return [NSError errorWithDomain:@"NVGMetal" code:code userInfo:@{ NSLocalizedDescriptionKey: s }];
}

/* WebGL: ANGLE (the GL ES layer of Chrome, Brave, Edge, Electron and WebKit) stops its Metal backend on any NVIDIA GPU
 * (feature disableMetalOnNvidia, a workaround for Apple's old NVIDIA Metal driver), and Chromium on macOS has no other
 * working backend: the GPU process exits and WebGL is gone. This device is not that driver, so the workaround is turned
 * off for every process that loads NVGMetal (no list of apps): ANGLE reads ANGLE_FEATURE_OVERRIDES_DISABLED when its
 * Metal display initializes, after Metal has loaded this bundle. Overrides the process already had are kept. Nothing is
 * claimed: ANGLE still checks the device's families and limits itself. NVG_ANGLE_METAL=0 leaves the variable alone. */
__attribute__((constructor)) static void NVGMTLAngleAllowMetal(void)
{
    const char *opt = getenv("NVG_ANGLE_METAL");
    if (opt && opt[0] == '0') return;
    static const char key[] = "ANGLE_FEATURE_OVERRIDES_DISABLED", rule[] = "disableMetalOnNvidia";
    const char *cur = getenv(key);
    if (cur && strstr(cur, rule)) return;
    char v[1024];
    if (cur && *cur) {
        if ((size_t)snprintf(v, sizeof v, "%s:%s", cur, rule) >= sizeof v) return;   /* never cut the app's own list */
    } else snprintf(v, sizeof v, "%s", rule);
    setenv(key, v, 1);
}

/* the bundle's resources: air2nvvm's GLVC templates and the device templates of NVIDIA's compiler (dp/cgopts) */
static NSString *resource(NSString *name)
{
    return [[NSBundle bundleForClass:[NVGMTLDevice class]] pathForResource:name ofType:nil];
}

/* the S3 key cache: per user, outside any app's container when the sandbox allows it, else $TMPDIR, else none (keys are donated
 * again in each process; nothing breaks) */
static NSString *key_cache_path(void)
{
    return [NVGMTLCacheBase() stringByAppendingPathComponent:@"s3keys.bin"];
}

/* MTLDevice.architecture: the GPU's name as the driver gives it (VkPhysicalDeviceProperties.deviceName). Apple's own
 * names (applegpu_g13p...) are Apple GPUs'; NVIDIA has no such identifier in what the driver reports, and NVGMetal
 * does not make one up from device ids. */
@interface NVGMTLArchitecture : MTLArchitecture
- (instancetype)initWithName:(NSString *)name;
@end
@implementation NVGMTLArchitecture { NSString *_nvgName; }
- (instancetype)initWithName:(NSString *)name { if ((self = [super init])) _nvgName = [name copy]; return self; }
- (NSString *)name { return _nvgName; }
- (id)copyWithZone:(NSZone *)zone { (void)zone; return self; }   /* immutable */
@end

/* ---- stage-in with dynamic strides (MTLBufferLayoutStrideDynamic) ----------------------------------------------------
 * The stage-in fetch takes each layout's stride as a constant (air2nvvm --stage-in), so a layout of dynamic stride is a
 * template (%DYNn%) and each set of strides the encoder gives (setBuffer:offset:attributeStride:atIndex:) is a variant
 * of the pipeline, built at the first dispatch that uses it and kept with the pipeline. */
static NSString *stage_in_with_strides(NSString *tmpl, const uint32_t *strides)
{
    NSMutableString *s = [tmpl mutableCopy];
    for (unsigned b = 0; b < 31; b++) {
        NSString *tok = [NSString stringWithFormat:@"%%DYN%u%%", b];
        [s replaceOccurrencesOfString:tok withString:[NSString stringWithFormat:@"%u", strides ? strides[b] : 0u]
                              options:0 range:NSMakeRange(0, s.length)];
    }
    return s;
}
@interface NVGMTLStageInVariants : NSObject
@property (nonatomic, strong) NVGMTLFunction *function;
@property (nonatomic, copy) NSString *label, *tmpl;
@property (nonatomic) NSUInteger maxThreads;
@property (nonatomic) BOOL icb;
@property (nonatomic, strong) NSMutableDictionary<NSString *, id> *cache;   /* stage-in string -> pipeline or NSError */
@end
@implementation NVGMTLStageInVariants
@end
static char kStageInVariants;
void NVGMTLStageInKeep(id pipeline, NVGMTLFunction *f, NSString *label, NSUInteger maxThreads, NSString *tmpl, BOOL icb)
{
    NVGMTLStageInVariants *v = [NVGMTLStageInVariants new];
    v.function = f; v.label = label; v.maxThreads = maxThreads; v.tmpl = tmpl; v.icb = icb;
    v.cache = [NSMutableDictionary new];
    objc_setAssociatedObject(pipeline, &kStageInVariants, v, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
}
BOOL NVGMTLStageInIsDynamic(id pipeline) { return pipeline && objc_getAssociatedObject(pipeline, &kStageInVariants) != nil; }
NVGMTLComputePipelineState *NVGMTLStageInVariant(NVGMTLComputePipelineState *p, const uint32_t *strides, NSError **error)
{
    NVGMTLStageInVariants *v = p ? objc_getAssociatedObject(p, &kStageInVariants) : nil;
    if (!v) return p;
    NSString *si = stage_in_with_strides(v.tmpl, strides);
    id hit;
    @synchronized (v) { hit = v.cache[si]; }
    if ([hit isKindOfClass:[NSError class]]) { if (error) *error = hit; return nil; }
    if (hit) return hit;
    NSError *e = nil;
    NVGMTLComputePipelineState *q = NVGMTLMakeComputePipelineStageIn((NVGMTLDevice *)p.device, v.function, v.label, v.maxThreads, si, &e);
    if (q) q.supportIndirectCommandBuffers = v.icb;
    else NVGMTLLog("compute pipeline %s: stage-in variant %s: %s", (v.label ?: @"").UTF8String, si.UTF8String, e.localizedDescription.UTF8String);
    @synchronized (v) { v.cache[si] = q ?: (e ?: NVGMTLError(MTLLibraryErrorCompileFailure, @"stage-in variant %@", si)); }
    if (!q && error) *error = e;
    return q;
}

@implementation NVGMTLDevice {
    struct nvg_frontal _f;
    struct nvg_device *_Atomic _core;      /* NULL while a lazy device is parked (-core opens it) */
    struct nvg_device_caps _caps;          /* what the device was made with, kept while it is parked */
    uint64_t _parkedWorkingSet;            /* recommendedMaxWorkingSetSize as the driver gave it when the device was made */
    pthread_mutex_t _openMu;
    BOOL _openFailed;
    NSString *_name;
    struct nvg_shader_cache *_appCache;   /* package 7: every stage compiled, kept for the app's next launch */
    struct nvg_sc_id _cacheId;
    BOOL _hasCacheId;
    uint64_t _registryID;                 /* the accelerator's IORegistry entry id, 0 when the port did not give one */
    NVGMTLArchitecture *_arch;
    struct nvg_kernel *_visSum; void *_visSumSrc;   /* nvg_vis_sum (NVGMTLBuiltinKernelCreate), for the core */
    struct nvg_kernel *_icbGather; void *_icbGatherSrc; int _icbGatherTried;   /* nvg_icb_gather, made on first use */
    struct nvg_kernel *_icbGatherC; void *_icbGatherCSrc; int _icbGatherCTried;   /* nvg_icb_gather_compute */
    NSHashTable *_icbPipelines;                     /* weak: render and compute pipelines with supportIndirectCommandBuffers */
}

/* Metal's device list (MTLCopyAllDevices -> MTLIOAccelService -> MTLAddDevice, the path of every AppKit window) asserts
 * that a driver's device conforms to MTLDeviceSPI as well as MTLDevice (19th K1: SecurityAgent aborted there). Apple's
 * drivers declare it on their concrete class; the protocol is not in the public SDK, so it is added from Metal's own
 * runtime metadata. MTLAddDevice then calls -initLimits, -initFeatureQueries and -initWorkarounds: what _MTLDevice
 * implements is inherited; one it lacks gets a method that does nothing (no feature queries or workarounds of Apple's
 * GPUs apply to this device), logged so the census sees it. */
static void nvg_noop_init(id self, SEL _cmd)
{
    (void)self;
    NVGMTLLog("%s: not implemented by Metal's base class, nothing to do for this device", sel_getName(_cmd));
}

/* every NVGMetal class names the selector it lacks before Objective-C aborts the process: the crash reports of
 * Metal's clients (iconservicesagent, CoreImage, 23rd K1) carry no "-[class selector]" text. The behaviour is
 * unchanged: the original -doesNotRecognizeSelector: still raises. */
/* MTLResourceSPI / MTLCommandBufferSPI / encoder protectionOptions (SkyLight MetalContext::SetProtectionOptions and
 * EnsureCurrentProtectionOptions call them without respondsToSelector: when WindowServer enforces content protection;
 * census on 26.x, P6). NVGMetal has no protected memory: the answer is always 0, and a nonzero request is logged and
 * not kept, so nobody is told content is protected when it is not. */
static NSUInteger nvg_protection_get(id self, SEL _cmd) { (void)self; (void)_cmd; return 0; }
static void nvg_protection_set(id self, SEL _cmd, NSUInteger o)
{
    (void)_cmd;
    if (o) NVGMTLLog("-[%s setProtectionOptions:0x%lx]: no protected memory in NVGMetal, the value stays 0",
                     object_getClassName(self), (unsigned long)o);
}
static void nvg_add_protection_options(void)
{
    static const char *const classes[] = {
        "NVGMTLCommandBuffer", "NVGMTLTexture", "NVGMTLSurfaceTexture", "NVGMTLBuffer", "NVGMTLNoCopyBuffer", "NVGMTLHeap",
        "NVGMTLRenderCommandEncoder", "NVGMTLComputeCommandEncoder", "NVGMTLBlitCommandEncoder",
        "NVGMTLParallelRenderCommandEncoder",
    };
    SEL get = sel_registerName("protectionOptions"), set = sel_registerName("setProtectionOptions:");
    for (size_t i = 0; i < sizeof classes / sizeof classes[0]; i++) {
        Class c = objc_getClass(classes[i]);
        if (!c) { NVGMTLLog("protectionOptions: class %s not found", classes[i]); continue; }
        if (!class_respondsToSelector(c, get)) class_addMethod(c, get, (IMP)nvg_protection_get, "Q16@0:8");
        if (!class_respondsToSelector(c, set)) class_addMethod(c, set, (IMP)nvg_protection_set, "v24@0:8Q16");
    }
}

/* Resource SPI that QuartzCore and SkyLight send without respondsToSelector: (P6 census, 26.x), on textures and buffers.
 * setResponsibleProcess: / setOwnerWithIdentity: move the memory's accounting to another task: NVGA charges the
 * allocating process and has no transfer, so the first is logged once and the second answers KERN_NOT_SUPPORTED.
 * didModifyData: has nothing to do: replaceRegion: and CPU writes reach the GPU without a flush here.
 * isComplete / waitUntilComplete: every command buffer committed before the call has finished on this device's queue
 * (more than the resource's own last use, never less). */
static void nvg_res_responsible(id self, SEL _cmd, int pid)
{
    (void)_cmd;
    static int once;
    if (!__atomic_exchange_n(&once, 1, __ATOMIC_RELAXED))
        NVGMTLLog("-[%s setResponsibleProcess:%d]: memory stays charged to this process (NVGA has no transfer); logged once",
                  object_getClassName(self), pid);
}
static int nvg_res_owner(id self, SEL _cmd, unsigned int token)
{
    (void)_cmd;
    NVGMTLLog("-[%s setOwnerWithIdentity:0x%x]: ownership transfer is not supported", object_getClassName(self), token);
    return 46;   /* KERN_NOT_SUPPORTED */
}
static void nvg_res_modified(id self, SEL _cmd) { (void)self; (void)_cmd; }
static struct nvg_pq *nvg_res_queue(id self)
{
    id dev = [(id<MTLResource>)self device];
    if (![dev isKindOfClass:[NVGMTLDevice class]]) return NULL;
    return nvg_device_queue(((NVGMTLDevice *)dev).core);
}
static BOOL nvg_res_is_complete(id self, SEL _cmd)
{
    (void)_cmd;
    struct nvg_pq *pq = nvg_res_queue(self);
    return !pq || nvg_pq_lost(pq) || nvg_pq_retired(pq) >= nvg_pq_committed(pq);
}
static void nvg_res_wait(id self, SEL _cmd)
{
    (void)_cmd;
    struct nvg_pq *pq = nvg_res_queue(self);
    if (!pq) return;
    uint64_t want = nvg_pq_committed(pq);
    /* woken by the completion that brings the queue there (Apple's OpenGL renderer's restoreData waits here from
     * glDrawElements); NVG_GL_WAIT_EVENT=0 polls as before */
    static int event = -1;
    if (event < 0) {
        const char *e = getenv("NVG_GL_WAIT_EVENT");
        event = !(e && e[0] == '0');
    }
    if (event) {
        if (nvg_pq_wait_retired(pq, want, 10000000000ull))
            NVGMTLLog("-[%s waitUntilComplete]: queue not idle after 10 s (retired %llu of %llu)", object_getClassName(self),
                      (unsigned long long)nvg_pq_retired(pq), (unsigned long long)want);
        return;
    }
    useconds_t us = 20;
    while (nvg_pq_retired(pq) < want && !nvg_pq_lost(pq)) { usleep(us); if (us < 1000) us *= 2; }
}
static void nvg_add_resource_spi(void)
{
    static const char *const classes[] = { "NVGMTLTexture", "NVGMTLBuffer", "NVGMTLNoCopyBuffer", "NVGMTLIndirectCommandBuffer",
                                           "NVGMTLAccelerationStructure" };
    static const struct { const char *sel, *types; IMP imp; } m[] = {
        { "setResponsibleProcess:", "v20@0:8i16", (IMP)nvg_res_responsible },
        { "setOwnerWithIdentity:", "i20@0:8I16", (IMP)nvg_res_owner },
        { "didModifyData", "v16@0:8", (IMP)nvg_res_modified },
        { "isComplete", "c16@0:8", (IMP)nvg_res_is_complete },
        { "waitUntilComplete", "v16@0:8", (IMP)nvg_res_wait },
    };
    for (size_t i = 0; i < sizeof classes / sizeof classes[0]; i++) {
        Class c = objc_getClass(classes[i]);
        if (!c) { NVGMTLLog("resource SPI: class %s not found", classes[i]); continue; }
        for (size_t j = 0; j < sizeof m / sizeof m[0]; j++) {
            SEL s = sel_registerName(m[j].sel);
            if (!class_respondsToSelector(c, s)) class_addMethod(c, s, m[j].imp, m[j].types);
        }
    }
}

static IMP nvg_dnrs_super;
static void nvg_dnrs(id self, SEL _cmd, SEL missing)
{
    NVGMTLLog("-[%s %s]: not implemented by NVGMetal (unrecognized selector)", object_getClassName(self), sel_getName(missing));
    ((void (*)(id, SEL, SEL))nvg_dnrs_super)(self, _cmd, missing);
}
/* the reference driver's forwarding net (plugin/NVMTLForward.m): a selector no NVGMetal class implements is not fatal. Its signature
 * comes from Apple's own declaration of the same selector (any MTL* protocol or the system's _MTL/MTLIOAccel classes),
 * else it is synthesised from the colons; the call returns zero and is named in the log as "SPI-STUB ... NOT
 * IMPLEMENTED" (with a warning when the return is a pointer), so the list of missing selectors is closed from the
 * system's own callers instead of one crash at a time. NVG_SPI_STRICT=1 restores log-then-abort. */
static IMP nvg_msfs_super;
static NSMutableDictionary<NSString *, NSString *> *nvg_enc_cache;
static NSMutableDictionary<NSString *, NSNumber *> *nvg_stub_count;
static NSString *nvg_apple_encoding(SEL sel)
{
    @synchronized ([NVGMTLDevice class]) {
        if (!nvg_enc_cache) nvg_enc_cache = [NSMutableDictionary new];
        if (!nvg_stub_count) nvg_stub_count = [NSMutableDictionary new];
        NSString *key = NSStringFromSelector(sel);
        NSString *hit = nvg_enc_cache[key];
        if (hit) return hit.length ? hit : nil;
        const char *enc = NULL;
        static const char *const apple[] = { "_MTLDevice", "_MTLCommandQueue", "_MTLCommandBuffer", "_MTLFunction", "_MTLLibrary",
            "MTLIOAccelDevice", "MTLIOAccelCommandQueue", "MTLIOAccelCommandBuffer", "MTLIOAccelResource", "MTLIOAccelBuffer",
            "MTLIOAccelTexture", "MTLIOAccelRenderCommandEncoder", "MTLIOAccelComputeCommandEncoder", "MTLIOAccelBlitCommandEncoder" };
        for (size_t i = 0; !enc && i < sizeof apple / sizeof apple[0]; i++) {
            Class c = objc_getClass(apple[i]);
            Method m = c ? class_getInstanceMethod(c, sel) : NULL;
            if (m) enc = method_getTypeEncoding(m);
        }
        if (!enc) {
            unsigned np = 0;
            Protocol *__unsafe_unretained *ps = objc_copyProtocolList(&np);
            for (unsigned i = 0; !enc && i < np; i++) {
                const char *pn = protocol_getName(ps[i]);
                if (!pn || (strncmp(pn, "MTL", 3) && strncmp(pn, "_MTL", 4))) continue;
                for (int req = 0; !enc && req < 2; req++) {
                    struct objc_method_description d = protocol_getMethodDescription(ps[i], sel, req == 0, YES);
                    if (d.name && d.types) enc = d.types;
                }
            }
            free(ps);
        }
        nvg_enc_cache[key] = enc ? @(enc) : @"";
        return enc ? nvg_enc_cache[key] : nil;
    }
}
static NSMethodSignature *nvg_msfs(id self, SEL _cmd, SEL sel)
{
    NSMethodSignature *s = ((NSMethodSignature *(*)(id, SEL, SEL))nvg_msfs_super)(self, _cmd, sel);
    if (s) return s;
    NSString *enc = nvg_apple_encoding(sel);
    if (enc) return [NSMethodSignature signatureWithObjCTypes:enc.UTF8String];
    int colons = 0;
    for (const char *p = sel_getName(sel); *p; p++) if (*p == ':') colons++;
    if (colons > 60) return nil;
    char t[80];
    int o = 0;
    t[o++] = '@'; t[o++] = '@'; t[o++] = ':';
    for (int i = 0; i < colons; i++) t[o++] = '@';
    t[o] = 0;
    return [NSMethodSignature signatureWithObjCTypes:t];
}
static void nvg_forward(id self, SEL _cmd, NSInvocation *inv)
{
    (void)_cmd;
    const char *cn = object_getClassName(self), *sn = sel_getName([inv selector]);
    long count;
    @synchronized ([NVGMTLDevice class]) {
        NSString *k = [NSString stringWithFormat:@"%s %s", cn, sn];
        count = nvg_stub_count[k].longValue + 1;
        nvg_stub_count[k] = @(count);
    }
    if (count <= 3 || count % 1000 == 0) {
        const char *rt = [[inv methodSignature] methodReturnType];
        int ptr = rt && (rt[0] == '^' || (rt[0] == 'r' && rt[1] == '^'));
        NVGMTLLog("SPI-STUB -[%s %s] (call #%ld, zero-returned, NOT IMPLEMENTED)%s", cn, sn, count,
                  ptr ? " POINTER RETURN: a caller that dereferences this NULL will crash" : "");
    }
    NSUInteger len = [[inv methodSignature] methodReturnLength];
    if (len) {
        void *z = calloc(1, len);
        if (z) { [inv setReturnValue:z]; free(z); }
    }
}
static void nvg_name_missing_selectors(void)
{
    Dl_info di;
    if (!dladdr((const void *)nvg_name_missing_selectors, &di) || !di.dli_fname) return;
    unsigned n = 0;
    const char **names = objc_copyClassNamesForImage(di.dli_fname, &n);
    SEL dnrs = @selector(doesNotRecognizeSelector:);
    nvg_dnrs_super = class_getMethodImplementation([NSObject class], dnrs);
    SEL msfs = @selector(methodSignatureForSelector:), fwd = @selector(forwardInvocation:);
    nvg_msfs_super = class_getMethodImplementation([NSObject class], msfs);
    const char *st = getenv("NVG_SPI_STRICT");
    const int strict = st && *st && *st != '0';
    for (unsigned i = 0; names && i < n; i++) {
        Class c = objc_getClass(names[i]);
        /* only classes whose own -doesNotRecognizeSelector: is NSObject's (Metal's base classes keep theirs) */
        if (c && class_getMethodImplementation(c, dnrs) == nvg_dnrs_super) class_addMethod(c, dnrs, (IMP)nvg_dnrs, "v@::");
        if (!strict && c && class_getMethodImplementation(c, msfs) == nvg_msfs_super) {
            class_addMethod(c, msfs, (IMP)nvg_msfs, "@@::");
            class_addMethod(c, fwd, (IMP)nvg_forward, "v@:@");
        }
    }
    free(names);
}

/* Switches for processes nobody launches by hand (WindowServer): NAME=VALUE lines, names beginning with NVG, from the
 * bundle's Resources/env.txt and /Users/Shared/xnu-nvg/env.txt (no sudo; the later file wins over the earlier, the
 * process's own environment over both). Each one is logged. A change needs the process restarted (logout for WS). */
static void nvg_env_files(void)
{
    NSString *res = [[NSBundle bundleForClass:[NVGMTLDevice class]] pathForResource:@"env" ofType:@"txt"];
    NSString *files[2] = { @"/Users/Shared/xnu-nvg/env.txt", res };   /* setenv without overwrite: the first wins */
    for (int i = 0; i < 2; i++) {
        if (!files[i]) continue;
        NSString *t = [NSString stringWithContentsOfFile:files[i] encoding:NSUTF8StringEncoding error:NULL];
        for (NSString *raw in [t componentsSeparatedByString:@"\n"]) {
            NSString *l = [raw stringByTrimmingCharactersInSet:[NSCharacterSet whitespaceCharacterSet]];
            NSRange eq = [l rangeOfString:@"="];
            if (![l hasPrefix:@"NVG"] || eq.location == NSNotFound || eq.location == 0) continue;
            NSString *k = [l substringToIndex:eq.location], *v = [l substringFromIndex:eq.location + 1];
            const int had = getenv(k.UTF8String) != NULL;
            setenv(k.UTF8String, v.UTF8String, 0);
            NVGMTLLog("env %s=%s from %s%s", k.UTF8String, v.UTF8String, files[i].UTF8String, had ? " (already set: kept)" : "");
        }
    }
}

/* NVG_CRASH_LOG=1 (env.txt reaches every process): a crash's backtrace to the unified log before the handler that was
 * there (Crashpad, Apple's reporter) runs. For processes whose crashes leave no report: Electron's GPU process died with
 * SIGSEGV twice on 14-dic (the app's window went white) and no report or minidump said where. */
#include <execinfo.h>
#include <signal.h>
static struct sigaction nvg_prev_sa[32];
/* the interrupted thread's registers, and the first words at each register that points at readable memory (read with
 * vm_read_overwrite: a bad address gives an error, not a second fault). The backtrace misses the faulting leaf when it
 * keeps no frame (objc_msgSend: No Man's Sky's SetTexture crash, 17-dic, fault 0x3b00000050 = a receiver whose isa
 * word is 0x3b00000040); the registers name it. x86_64 only. */
#include <sys/ucontext.h>
#include <mach/mach.h>
#include <objc/runtime.h>
static int nvg_peek(uint64_t a, void *out, size_t n)
{
    vm_size_t got = 0;
    if (a < 0x1000) return -1;
    return vm_read_overwrite(mach_task_self(), (vm_address_t)a, n, (vm_address_t)out, &got) == KERN_SUCCESS && got == n ? 0 : -1;
}
static void nvg_crash_regs(void *uc)
{
#if defined(__x86_64__)
    if (!uc) return;
    const ucontext_t *u = uc;
    if (!u->uc_mcontext) return;
    const struct __darwin_x86_thread_state64 *t = &u->uc_mcontext->__ss;
    const struct { const char *n; uint64_t v; } r[] = {
        { "rip", t->__rip }, { "rsp", t->__rsp }, { "rbp", t->__rbp }, { "rax", t->__rax }, { "rbx", t->__rbx },
        { "rcx", t->__rcx }, { "rdx", t->__rdx }, { "rdi", t->__rdi }, { "rsi", t->__rsi }, { "r8", t->__r8 },
        { "r9", t->__r9 }, { "r10", t->__r10 }, { "r11", t->__r11 }, { "r12", t->__r12 }, { "r13", t->__r13 },
        { "r14", t->__r14 }, { "r15", t->__r15 } };
    for (unsigned i = 0; i < sizeof r / sizeof *r; i++) {
        uint64_t w[6];
        Dl_info di;
        const char *sym = dladdr((const void *)r[i].v, &di) && di.dli_sname ? di.dli_sname : "";
        if (!nvg_peek(r[i].v, w, sizeof w))
            os_log_fault(nvg_log_handle(), "NVGMetal: crash: %{public}s=%{public}llx %{public}s [%{public}llx %{public}llx %{public}llx %{public}llx %{public}llx %{public}llx]",
                         r[i].n, (unsigned long long)r[i].v, sym, (unsigned long long)w[0], (unsigned long long)w[1],
                         (unsigned long long)w[2], (unsigned long long)w[3], (unsigned long long)w[4], (unsigned long long)w[5]);
        else
            os_log_fault(nvg_log_handle(), "NVGMetal: crash: %{public}s=%{public}llx %{public}s", r[i].n, (unsigned long long)r[i].v, sym);
    }
    /* the return address on top of the stack: the caller of a leaf that keeps no frame (objc_msgSend) */
    uint64_t top = 0;
    Dl_info di;
    if (!nvg_peek(t->__rsp, &top, sizeof top) && dladdr((const void *)top, &di))
        os_log_fault(nvg_log_handle(), "NVGMetal: crash: [rsp] = %{public}llx %{public}s + %{public}llu (%{public}s)", (unsigned long long)top,
                     di.dli_sname ?: "?", (unsigned long long)(top - (uint64_t)di.dli_saddr), di.dli_fname ?: "?");
    /* rsi as a selector: a message's name when the fault is in objc_msgSend */
    char name[64] = { 0 };
    if (!nvg_peek(t->__rsi, name, sizeof name - 1)) {
        int ok = name[0] != 0;
        for (unsigned k = 0; k < sizeof name && name[k]; k++) if (name[k] < 0x20 || name[k] > 0x7e) { ok = 0; break; }
        if (ok) os_log_fault(nvg_log_handle(), "NVGMetal: crash: rsi as a selector: %{public}s", name);
    }
#else
    (void)uc;
#endif
}
static void nvg_crash_handler(int sig, siginfo_t *si, void *uc)
{
    /* A process may take these signals on purpose and go on: a JVM's implicit null checks are SIGSEGVs its own handler
     * turns into exceptions (Minecraft, 18-dic: 11 in 40 s around a screenshot, each one logged with a backtrace while
     * the game ran). So only the first few are logged, and the 20 s alarm below is taken back when the handler that was
     * there returns (the process goes on: an alarm left armed would end it 20 s later). */
    static _Atomic unsigned seen;
    const unsigned nth = atomic_fetch_add(&seen, 1);
    const int log = nth < 4;
    if (log) {
        /* first, before anything here can block (backtrace_symbols and os_log allocate: a fault inside malloc deadlocks
         * them), and the handler that was there may never return (No Man's Sky, final13/final20: hung after a SIGSEGV):
         * 20 s later SIGALRM, unblocked and at its default action, ends the process */
        signal(SIGALRM, SIG_DFL);
        sigset_t al; sigemptyset(&al); sigaddset(&al, SIGALRM); pthread_sigmask(SIG_UNBLOCK, &al, NULL);
        alarm(20);
        void *pcs[64];
        const int n = backtrace(pcs, 64);
        char **sym = backtrace_symbols(pcs, n);
        os_log_fault(nvg_log_handle(), "NVGMetal: crash: signal %{public}d at %{public}p in pid %{public}d (%{public}d frames)%{public}s", sig,
                     si ? si->si_addr : NULL, getpid(), n, nth == 3 ? "; later signals are not logged" : "");
        for (int i = 0; i < n; i++) os_log_fault(nvg_log_handle(), "NVGMetal: crash: #%{public}d %{public}s", i, sym ? sym[i] : "?");
        nvg_crash_regs(uc);
    }
    struct sigaction *p = &nvg_prev_sa[sig & 31];
    if (p->sa_flags & SA_SIGINFO) { if (p->sa_sigaction) { p->sa_sigaction(sig, si, uc); if (log) alarm(0); return; } }
    else if (p->sa_handler != SIG_DFL && p->sa_handler != SIG_IGN) { p->sa_handler(sig); if (log) alarm(0); return; }
    signal(sig, SIG_DFL); raise(sig);
}
/* NVG_TLV_GUARD=1: No Man's Sky died in its own thread-local accessor (SetTexture -> AllocShaderBufferMemory: callq
 * *(%rdi) through the TLV descriptor jumped to 0, to the stack, or faulted at 0x18; 15/16-dic) although dyld had set the
 * descriptor: something in the process wrote over its __thread_vars. The pages that hold only the thread-local sections
 * (__thread_vars, __thread_data, __thread_bss: descriptors and initial values, never written once dyld has bound them)
 * of every image loaded before NVGMetal are made read-only, so the write that would corrupt them faults where it is
 * made, and NVG_CRASH_LOG prints who made it. Diagnostic only: off unless asked. */
#include <mach-o/dyld.h>
#include <mach-o/getsect.h>
#include <sys/mman.h>
struct nvg_tlv_desc { void *thunk; unsigned long key, offset; };
static void nvg_tlv_guard(void)
{
    const char *e = getenv("NVG_TLV_GUARD");
    if (!e || e[0] != '1') return;
    const uintptr_t pg = (uintptr_t)getpagesize();
    unsigned guarded = 0;
    for (uint32_t i = 0; i < _dyld_image_count(); i++) {
        const struct mach_header_64 *h = (const struct mach_header_64 *)_dyld_get_image_header(i);
        if (!h || h->magic != MH_MAGIC_64) continue;
        unsigned long nv = 0, nd = 0, nb = 0;
        uint8_t *v = getsectiondata(h, "__DATA", "__thread_vars", &nv);
        if (!v || !nv) continue;
        uint8_t *dd = getsectiondata(h, "__DATA", "__thread_data", &nd);
        uint8_t *bb = getsectiondata(h, "__DATA", "__thread_bss", &nb);
        /* every descriptor bound: else dyld has yet to write them (an image still being set up) */
        const struct nvg_tlv_desc *t = (const struct nvg_tlv_desc *)v;
        int bound = 1;
        for (unsigned long k = 0; k < nv / sizeof *t; k++) if (!t[k].thunk) bound = 0;
        if (!bound) continue;
        uintptr_t lo = (uintptr_t)v, hi = lo + nv;
        if (dd && nd && (uintptr_t)dd >= hi && (uintptr_t)dd - hi < 64) hi = (uintptr_t)dd + nd;
        if (bb && nb && (uintptr_t)bb >= hi && (uintptr_t)bb - hi < 64) hi = (uintptr_t)bb + nb;
        const uintptr_t a = (lo + pg - 1) & ~(pg - 1), b = hi & ~(pg - 1);   /* whole pages only: nothing else shares them */
        const char *name = _dyld_get_image_name(i);
        if (b <= a) {
            NVGMTLLog("TLV guard: %s: thread-local sections %p-%p fill no whole page (not guarded)", name ?: "?", (void *)lo, (void *)hi);
            continue;
        }
        const int r = mprotect((void *)a, b - a, PROT_READ);
        NVGMTLLog("TLV guard: %s: %lu descriptors at %p, pages %p-%p read-only%s", name ?: "?", nv / sizeof *t, (void *)lo,
                  (void *)a, (void *)b, r ? " FAILED" : "");
        if (!r) guarded++;
    }
    NVGMTLLog("TLV guard: %u images guarded (a write to them faults: NVG_CRASH_LOG names the writer)", guarded);
}
/* NVG_ZOMBIES=1: NVGMetal's objects are never freed. Their -dealloc runs (ivars and C state are released) and the
 * object becomes an NVGZombie: any later message (an app or Metal using an encoder, buffer, texture ... after its last
 * release) logs the class it was, the selector and the caller, then aborts. No Man's Sky jumped to 0, to its stack or
 * faulted at 0x18 right after objc_msgSend to an argument encoder (AllocShaderBufferMemory, 16/17-dic): the pattern of a
 * message to a freed object. Diagnostic only: memory grows; off unless asked. */
static const char *nvg_zombie_image;
static IMP nvg_nsobject_dealloc;
static Class nvg_zombie_class;
static id nvg_zombie_forward(__unsafe_unretained id self, SEL _cmd, SEL sel)
{
    (void)_cmd;
    const char *was = ((const char *const *)(__bridge void *)self)[1];   /* the class name, kept in the word after isa */
    void *pcs[16];
    const int n = backtrace(pcs, 16);
    char **sym = backtrace_symbols(pcs, n);
    os_log_fault(nvg_log_handle(), "NVGMetal: zombie: -[%{public}s %{public}s] sent to a freed object %{public}p",
                 was ?: "?", sel_getName(sel), (__bridge void *)self);
    for (int i = 1; i < n; i++) os_log_fault(nvg_log_handle(), "NVGMetal: zombie: #%{public}d %{public}s", i, sym ? sym[i] : "?");
    abort();
}
static void nvg_zombie_initialize(__unsafe_unretained id self, SEL _cmd) { (void)self; (void)_cmd; }
static void nvg_zombie_dealloc(__unsafe_unretained id self, SEL _cmd)
{
    Class c = object_getClass(self);
    const char *img = c ? class_getImageName(c) : NULL;
    if (!img || !nvg_zombie_image || strcmp(img, nvg_zombie_image)) { ((void (*)(id, SEL))nvg_nsobject_dealloc)(self, _cmd); return; }
    const char *name = class_getName(c);
    /* ivars released, associated objects removed, as a real free would (objc_destructInstance: not callable under ARC) */
    static void *(*destruct)(id);
    if (!destruct) destruct = (void *(*)(id))dlsym(RTLD_DEFAULT, "objc_destructInstance");
    if (!destruct) { ((void (*)(id, SEL))nvg_nsobject_dealloc)(self, _cmd); return; }
    destruct(self);
    object_setClass(self, nvg_zombie_class);
    /* the class name, in the word after isa (every object has at least 16 bytes) */
    if (class_getInstanceSize(c) >= 2 * sizeof(void *)) ((const char **)(__bridge void *)self)[1] = name;
    else ((const char **)(__bridge void *)self)[1] = "?";
}
static void nvg_zombies(void)
{
    const char *e = getenv("NVG_ZOMBIES");
    if (!e || e[0] != '1') return;
    Dl_info di;
    if (!dladdr((const void *)nvg_zombies, &di) || !di.dli_fname) return;
    nvg_zombie_image = class_getImageName([NVGMTLDevice class]) ?: di.dli_fname;
    nvg_zombie_class = objc_allocateClassPair(Nil, "NVGZombie", 0);
    if (!nvg_zombie_class) { NVGMTLLog("zombies: NVGZombie class not made"); return; }
    class_addMethod(nvg_zombie_class, @selector(forwardingTargetForSelector:), (IMP)nvg_zombie_forward, "@@::");
    class_addMethod(object_getClass(nvg_zombie_class), @selector(initialize), (IMP)nvg_zombie_initialize, "v@:");   /* a root class: its own +initialize */
    objc_registerClassPair(nvg_zombie_class);
    Method m = class_getInstanceMethod([NSObject class], NSSelectorFromString(@"dealloc"));
    nvg_nsobject_dealloc = method_setImplementation(m, (IMP)nvg_zombie_dealloc);
    NVGMTLLog("zombies on (NVG_ZOMBIES=1): NVGMetal objects of %s are kept as NVGZombie after their last release", nvg_zombie_image);
}
static void nvg_crash_log(void)
{
    const char *e = getenv("NVG_CRASH_LOG");
    if (!e || e[0] != '1') return;
    /* SIGTRAP too: Chromium's CHECKs and its GPU watchdog end the GPU process with it (Claude's window went white 4 times
     * on 19-dic with exit code 5) */
    const int sigs[] = { SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGABRT, SIGTRAP };
    for (unsigned i = 0; i < sizeof sigs / sizeof *sigs; i++) {
        struct sigaction sa = { 0 };
        sa.sa_sigaction = nvg_crash_handler; sa.sa_flags = SA_SIGINFO | SA_ONSTACK; sigemptyset(&sa.sa_mask);
        sigaction(sigs[i], &sa, &nvg_prev_sa[sigs[i] & 31]);
    }
    NVGMTLLog("crash log on (NVG_CRASH_LOG=1): SIGSEGV/SIGBUS/SIGILL/SIGFPE/SIGABRT/SIGTRAP backtraces go to the unified log");
}

+ (void)load
{
    nvg_env_files();
    nvg_crash_log();
    nvg_tlv_guard();
    nvg_zombies();
    /* A surface whose rows the driver's linear image cannot match (Chromium/Electron's 7616 against 7680, IOSurface's
     * 64 against the driver's 128) goes by the CPU route, as in the reference driver (nvmtlSurfaceIn: the seed and the VRAM
     * generation decide, the pages are read under the IOSurface lock). */
    nvg_name_missing_selectors();
    nvg_add_protection_options();
    nvg_add_resource_spi();
    Protocol *spi = objc_getProtocol("MTLDeviceSPI");
    if (!spi) NVGMTLLog("Metal has no MTLDeviceSPI protocol: MTLCopyAllDevices may refuse NVGMTLDevice");
    else if (!class_conformsToProtocol(self, spi) && !class_addProtocol(self, spi)) NVGMTLLog("cannot add MTLDeviceSPI to NVGMTLDevice");
    const char *inits[] = { "initLimits", "initFeatureQueries", "initWorkarounds" };
    for (unsigned i = 0; i < sizeof inits / sizeof *inits; i++) {
        SEL s = sel_registerName(inits[i]);
        if (!class_respondsToSelector(self, s)) class_addMethod(self, s, (IMP)nvg_noop_init, "v@:");
    }
}

- (instancetype)initWithAcceleratorPort:(mach_port_t)port
{
    /* super first: returning nil before it would free an object whose base was never initialised (Metal's device list
     * builder then crashes); after it, nil is a clean refusal and Metal lists no device */
    self = [super initWithAcceleratorPort:port];
    if (!self) { NVGMTLLog("MTLIOAccelDevice refused accelerator port %u", port); return nil; }
    NSString *tpl = resource(@"templates"), *dpt = resource(@"dp-templates"), *cl = resource(@"compute-layout"), *gl = resource(@"graphics-layout"), *kc = key_cache_path();
    if (!tpl || !dpt) { NVGMTLLog("no device: the bundle lacks templates or dp-templates"); return nil; }
    char why[1024];   /* the facade's reason (nvg_ngi.c) fits whole */
    if (nvg_frontal_open(getprogname(), tpl.fileSystemRepresentation, dpt.fileSystemRepresentation, kc.fileSystemRepresentation,
                         cl.fileSystemRepresentation, gl.fileSystemRepresentation, &_f, why, sizeof why)) {
        NVGMTLLog("no device for %s: %s", getprogname(), why);
        return nil;
    }
    pthread_mutex_init(&_openMu, NULL);
    _caps = *nvg_device_caps(_f.device);
    _parkedWorkingSet = nvg_device_working_set(_f.device);
    /* Lazy device: the driver charges every VkDevice its own channel and context memory on the card (20-dic: ~41 MiB, 28
     * of it under no process), and every UI process opens an MTLDevice, most never to draw. What the device answers is
     * kept (_caps) and the device itself is made again with the first work (-core). Not for WindowServer (the desktop's
     * own device stays as it is), nor with NGX started (its features live on the device). NVG_LAZY_DEVICE=0 turns it off. */
    const char *lz = getenv("NVG_LAZY_DEVICE");
    const BOOL lazy = !(lz && lz[0] == '0') && strcmp(getprogname(), "WindowServer") && !_f.ngx;
    if (lazy && !nvg_frontal_park(&_f)) {
        NVGMTLLog("device parked for %s: the Vulkan device is made with the first GPU work", getprogname());
    } else if (![self attachCore:why length:sizeof why]) {
        NVGMTLLog("no device for %s: %s", getprogname(), why);
        nvg_frontal_close(&_f);
        return nil;
    }
    const struct nvg_device_caps *caps = &_caps;
    _name = [NSString stringWithUTF8String:caps->props.deviceName];
    _arch = [[NVGMTLArchitecture alloc] initWithName:_name];
    if (IORegistryEntryGetRegistryEntryID(port, &_registryID) != KERN_SUCCESS) _registryID = 0;
    /* the pipeline cache (NVGMTLPipelineCache.m): without it pipelines are compiled every time, nothing else changes */
    if ((_appCache = NVGMTLAppCacheOpen(caps, tpl, dpt, cl, &_cacheId, &_hasCacheId))) {
        nvg_shader_set_cache(_f.shader, _appCache);
        if (atomic_load(&_core)) NVGMTLRecipesStart(self, _f.shader);   /* D1: last run's stages compiled again before the app asks */
    }
    /* Apple's limit tables are filled from featureProfile by -initLimits, which _MTLDevice offers */
    SEL il = sel_registerName("initLimits");
    if ([self respondsToSelector:il]) ((void (*)(id, SEL))objc_msgSend)(self, il);
    NVGMTLCapsLog(self);   /* what this device announces and why (NVGMTLCaps.m) */
    NVGMTLLog("device %s on accelerator port %u (registry id 0x%llx%s) for %s: %llu MiB VRAM, keys %s, compute layout %s, graphics layout %s",
              caps->props.deviceName, port, (unsigned long long)_registryID, _registryID ? "" : ": the port is no registry entry, Metal's base answers",
              getprogname(), (unsigned long long)(caps->device_local_bytes >> 20), kc ? kc.UTF8String : "not cached",
              _f.compute_layout ? "measured" : "NOT measured (compute pipelines refused)",
              _f.graphics_layout ? "measured" : "NOT measured (render pipelines refused)");
    NVGMTLVideoStart(port);
    NVGMTLMetalFXInstall(self);   /* MetalFX temporal scalers -> DLSS on this device, when it has NGX (NVGMTLMetalFX.m) */
    return self;
}

/* the packages' start on a device just made (at init, or by a lazy -core): sync, textures, the visibility-sum kernel */
- (BOOL)attachCore:(char *)why length:(size_t)n
{
    struct nvg_device *d = _f.device;
    if (nvg_sync_device_init(d, why, n)) { char w[256]; snprintf(w, sizeof w, "sync: %s", why); snprintf(why, n, "%s", w); return NO; }
    if (nvg_texture_package_init(d)) { snprintf(why, n, "textures: no memory for the package's state"); return NO; }
    atomic_store(&_core, d);   /* before the kernel: NVGMTLBuiltinKernelCreate reaches the device through -core */
    /* a Private visibility buffer's accumulated offsets are summed by this kernel (nvg_render.c); without the measured
     * compute layout there is none and that case stays refused with its reason */
    if (_f.compute_layout && !_visSum &&
        (_visSum = NVGMTLBuiltinKernelCreate(self, nvg_vis_sum_air, sizeof nvg_vis_sum_air, NVG_VIS_SUM_ENTRY, &_visSumSrc)))
        nvg_device_set_vis_sum_kernel(d, _visSum);
    return YES;
}
- (struct nvg_device *)core
{
    struct nvg_device *d = atomic_load_explicit(&_core, memory_order_acquire);
    if (d) return d;
    pthread_mutex_lock(&_openMu);
    if (!(d = atomic_load(&_core)) && !_openFailed) {
        char why[1024];
        const uint64_t t0 = clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
        if (nvg_frontal_device_open(&_f, why, sizeof why) || ![self attachCore:why length:sizeof why]) {
            _openFailed = YES;   /* once: every later call answers NULL at once, as a device refused at init would */
            NVGMTLLog("lazy device for %s NOT opened: %s", getprogname(), why);
        } else {
            d = atomic_load(&_core);
            NVGMTLLog("lazy device opened for %s in %llu ms", getprogname(), (unsigned long long)((clock_gettime_nsec_np(CLOCK_UPTIME_RAW) - t0) / 1000000));
            if (_appCache) NVGMTLRecipesStart(self, _f.shader);
        }
    }
    pthread_mutex_unlock(&_openMu);
    return d;
}
- (BOOL)coreOpen { return atomic_load(&_core) != NULL; }
- (const struct nvg_device_caps *)nvgCaps { return &_caps; }

- (void)dealloc
{
    struct nvg_device *core = atomic_load(&_core);
    if (core) nvg_device_set_vis_sum_kernel(core, NULL);
    NVGMTLBuiltinKernelDestroy(self, _visSum, _visSumSrc);
    if (core) nvg_device_set_icb_gather_kernel(core, NULL);
    NVGMTLBuiltinKernelDestroy(self, _icbGather, _icbGatherSrc);
    NVGMTLBuiltinKernelDestroy(self, _icbGatherC, _icbGatherCSrc);
    nvg_frontal_close(&_f);
    nvg_shader_cache_destroy(_appCache);   /* after the compiler that used it */
}

- (BOOL)nvgICBGatherReady
{
    @synchronized (self) {
        if (!_icbGatherTried) {
            _icbGatherTried = 1;
            if (_f.compute_layout &&
                (_icbGather = NVGMTLBuiltinKernelCreate(self, nvg_icb_gather_air, sizeof nvg_icb_gather_air, NVG_ICB_GATHER_ENTRY, &_icbGatherSrc)))
                nvg_device_set_icb_gather_kernel(self.core, _icbGather);
            else NVGMTLLog("nvg_icb_gather: not made (%s): executions of GPU-encoded indirect command buffers are refused",
                           _f.compute_layout ? "the kernel did not compile" : "no measured compute layout");
        }
        return _icbGather != NULL;
    }
}
- (BOOL)nvgICBGatherComputeReady
{
    @synchronized (self) {
        if (!_icbGatherCTried) {
            _icbGatherCTried = 1;
#ifdef NVG_ICB_GATHER_COMPUTE_ENTRY
            if (_f.compute_layout &&
                (_icbGatherC = NVGMTLBuiltinKernelCreate(self, nvg_icb_gather_air, sizeof nvg_icb_gather_air, NVG_ICB_GATHER_COMPUTE_ENTRY, &_icbGatherCSrc)))
                nvg_device_set_icb_gather_compute_kernel(self.core, _icbGatherC);
            else
#endif
                NVGMTLLog("nvg_icb_gather_compute: not made (%s): compute executions of GPU-encoded indirect command buffers are refused",
                          _f.compute_layout ? "the kernel did not compile, or this build lacks it" : "no measured compute layout");
        }
        return _icbGatherC != NULL;
    }
}
- (void)nvgAddICBPipeline:(id)pipeline
{
    if (!pipeline) return;
    @synchronized (self) { if (!_icbPipelines) _icbPipelines = [NSHashTable weakObjectsHashTable]; [_icbPipelines addObject:pipeline]; }
}
- (NSArray *)nvgICBPipelines { @synchronized (self) { return _icbPipelines ? _icbPipelines.allObjects : @[]; } }
/* M1/PB1 on the desktop: a real GPU fault on request, to see this process (WindowServer included) rebuild its device.
 * Only for a file /Users/Shared/xnu-nvg/live/FAULT_TEST-<process> owned by root (sudo) and less than 60 s old, once per
 * process: a kernel writes to an unmapped address (one Xid, this process's). docs/B5-PRUEBA-ESCRITORIO.md */
- (void)nvgFaultTestIfAsked
{
    static _Atomic int done;
    static _Atomic long next;
    const long now = (long)time(NULL);
    if (atomic_load(&done) || now < atomic_load(&next)) return;
    atomic_store(&next, now + 1);
    char path[256];
    struct stat st;
    snprintf(path, sizeof path, "/Users/Shared/xnu-nvg/live/FAULT_TEST-%s", getprogname());
    if (stat(path, &st) || st.st_uid != 0 || now - (long)st.st_mtime > 60 || atomic_exchange(&done, 1)) return;
    NVGMTLLog("fault test asked (%s): one write to an unmapped GPU address", path);
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_UTILITY, 0), ^{
        NSError *e = nil;
        id<MTLLibrary> lib = [self newLibraryWithSource:@"kernel void nvg_fault(constant ulong &a [[buffer(0)]]) "
                                                         "{ *reinterpret_cast<device uint *>(a) = 1; }" options:nil error:&e];
        id<MTLFunction> fn = [lib newFunctionWithName:@"nvg_fault"];
        id<MTLComputePipelineState> ps = fn ? [self newComputePipelineStateWithFunction:fn error:&e] : nil;
        if (!ps) { NVGMTLLog("fault test: no pipeline: %s", e.localizedDescription.UTF8String ?: "?"); return; }
        id<MTLCommandBuffer> cb = [[self newCommandQueue] commandBuffer];
        id<MTLComputeCommandEncoder> c = [cb computeCommandEncoder];
        const uint64_t bad = 0xdead00000000ull;
        [c setComputePipelineState:ps];
        [c setBytes:&bad length:sizeof bad atIndex:0];
        [c dispatchThreadgroups:MTLSizeMake(1, 1, 1) threadsPerThreadgroup:MTLSizeMake(1, 1, 1)];
        [c endEncoding];
        [cb commit];
        [cb waitUntilCompleted];
        NVGMTLLog("fault test: command buffer status %lu error %s", (unsigned long)cb.status, cb.error.localizedDescription.UTF8String ?: "none");
    });
}
- (void)nvgRecoverIfLost
{
    [self nvgFaultTestIfAsked];
    struct nvg_device *core = atomic_load(&_core);
    if (!core || !nvg_device_lost(core)) return;
    static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
    static char last[256];
    pthread_mutex_lock(&mu);
    char why[256];
    NVGMTLCompileExclusive();   /* no pipeline is made on the S3 context while it moves to the new device */
    const int r = nvg_frontal_recover(&_f, why, sizeof why);
    NVGMTLCompileUnlock();
    if (r == 0) { NVGMTLLog("device rebuilt after a GPU fault (generation %u)", nvg_device_generation(core)); last[0] = 0; }
    else if (r < 0 && strcmp(last, why)) { NVGMTLLog("device lost, not rebuilt: %s", why); snprintf(last, sizeof last, "%s", why); }
    pthread_mutex_unlock(&mu);
}
- (struct nvg_shader *)shaderCompiler { return _f.shader; }
- (struct nvg_s3_ctx *)s3 { (void)self.core; return _f.s3; }   /* pipelines are made on the device: open it */
- (BOOL)computeLayoutMeasured { return _f.compute_layout != 0; }
- (BOOL)graphicsLayoutMeasured { return _f.graphics_layout != 0; }
- (void *)runtime { return _f.runtime; }
- (struct nvg_ngx *)ngx { return _f.ngx; }
- (const struct nvg_sc_id *)pipelineCacheIdentity { return _hasCacheId ? &_cacheId : NULL; }

/* ---- identity and limits ----------------------------------------------------------------------------------------- */
- (NSString *)name { return _name; }
- (MTLArchitecture *)architecture { return _arch; }
/* the IOAccelerator service's registry entry id (what MTLCopyAllDevices matches displays and IOKit with); when the
 * port Metal gave is not a registry entry, MTLIOAccelDevice's own answer */
- (uint64_t)registryID
{
    if (_registryID) return _registryID;
    struct objc_super sup = { self, class_getSuperclass([NVGMTLDevice class]) };
    if (![sup.super_class instancesRespondToSelector:_cmd]) return 0;
    return ((uint64_t (*)(struct objc_super *, SEL))objc_msgSendSuper)(&sup, _cmd);
}
- (NSString *)vendorName { return @"NVIDIA"; }
/* where the GPU sits: a PCIe card in a slot (Apple's base said BuiltIn, 0, with a transfer rate of 0: an integrated GPU's
 * answers). maxTransferRate: the PCIe link's, from IOPCIExpressLinkStatus of the GPU's PCI device (speed bits 3:0,
 * width bits 9:4), per lane after line coding; 0 when the registry does not say */
- (MTLDeviceLocation)location { return MTLDeviceLocationSlot; }
static uint64_t nvg_pcie_rate(uint64_t rid)
{
    if (!rid) return 0;
    io_registry_entry_t e = IOServiceGetMatchingService(kIOMainPortDefault, IORegistryEntryIDMatching(rid));
    uint64_t rate = 0;
    for (int up = 0; e && up < 8 && !rate; up++) {
        CFTypeRef v = IORegistryEntryCreateCFProperty(e, CFSTR("IOPCIExpressLinkStatus"), kCFAllocatorDefault, 0);
        if (v && CFGetTypeID(v) == CFNumberGetTypeID()) {
            uint32_t st = 0;
            CFNumberGetValue((CFNumberRef)v, kCFNumberSInt32Type, &st);
            static const uint64_t lane[7] = { 0, 250000000ull, 500000000ull, 984615384ull, 1969230769ull, 3938461538ull, 7876923077ull };
            const uint32_t speed = st & 0xf, width = (st >> 4) & 0x3f;
            if (speed && speed < 7 && width) rate = lane[speed] * width;
        }
        if (v) CFRelease(v);
        io_registry_entry_t parent = 0;
        if (IORegistryEntryGetParentEntry(e, kIOServicePlane, &parent) != KERN_SUCCESS) parent = 0;
        IOObjectRelease(e);
        e = parent;
    }
    if (e) IOObjectRelease(e);
    return rate;
}
- (uint64_t)maxTransferRate
{
    static uint64_t rate;
    static dispatch_once_t once;
    dispatch_once(&once, ^{ rate = nvg_pcie_rate(self.registryID); });
    return rate;
}
- (BOOL)hasUnifiedMemory { return NO; }
- (BOOL)isLowPower { return NO; }
- (BOOL)isHeadless { return NO; }
- (BOOL)isRemovable { return NO; }
- (MTLSize)maxThreadsPerThreadgroup
{
    const struct nvg_device_caps *c = (&_caps);
    return MTLSizeMake(MIN(c->max_group_size[0], c->max_threads_per_group), MIN(c->max_group_size[1], c->max_threads_per_group),
                       MIN(c->max_group_size[2], c->max_threads_per_group));
}
- (NSUInteger)maxThreadgroupMemoryLength { return (&_caps)->max_threadgroup_memory; }
- (NSUInteger)maxComputeThreadgroupMemory { return (&_caps)->max_threadgroup_memory; }
/* Not a fixed share of the card (the reference driver holds 29% back): the budget the driver gives this process now, as the
 * driver gives it (nvg_memmgr.h). What a pool sized to it cannot get is collected,
 * moved by the pager or spilled to system memory by nvg-core. NVG_WS_RESERVE_MB (MiB) holds some back. */
- (uint64_t)recommendedMaxWorkingSetSize
{
    struct nvg_device *d = atomic_load(&_core);
    return d ? nvg_device_working_set(d) : _parkedWorkingSet;   /* parked: the driver's budget when the device was made */
}
- (NSUInteger)currentAllocatedSize { struct nvg_device *d = atomic_load(&_core); return d ? (NSUInteger)nvg_device_allocated(d) : 0; }   /* every resource, not buffers alone */
/* SEL-003: SPI that frameworks (Apple's GL, MPS, Core ML) read for sizing: the card's SMs as the driver reports them
 * (VK_NV_shader_sm_builtins; 0 when it does not), and the device-local heap that Private resources live in */
- (unsigned int)gpuCoreCount { return (&_caps)->sm_count; }
- (uint64_t)dedicatedMemorySize { return (&_caps)->private_heap_bytes; }
- (BOOL)supportsInt64 { return YES; }   /* nvg_device_create refuses a device without shaderInt64 */
- (NSUInteger)featureProfile { return 10002; }   /* Apple's profile value for a discrete Mac GPU (MetalTest's census) */
/* SPI that new_compositor reads (P6, README-caps.md): answered here instead of from Apple's featureProfile/initLimits
 * tables, so nothing the base class assumes for its own GPUs reaches WindowServer */
- (BOOL)supportsMemorylessRenderTargets { return NO; }   /* claim MEMORYLESS is OFF; such textures and heaps are Private (NVGMTLTextures.m storage_mode) */
- (BOOL)supportsYCBCRFormats12 { return NO; }            /* the textures package imports 8-bit 420v/420f planes only */
- (BOOL)supportPriorityBand { return NO; }               /* no queue priority bands on the NVGA command path */
- (uint64_t)peerGroupID { return 0; }                    /* no peer group: one discrete GPU */
- (NSUInteger)maxTextureWidth2D { return (&_caps)->props.limits.maxImageDimension2D; }
- (NSUInteger)maxTextureHeight2D { return (&_caps)->props.limits.maxImageDimension2D; }
/* supportsFamily, maxBufferLength and the other capability answers: package P6, NVGMTLCaps.m (nvg_caps) */

/* ---- queues -------------------------------------------------------------------------------------------------------- */
- (id<MTLCommandQueue>)newCommandQueue { return [self newCommandQueueWithMaxCommandBufferCount:64]; }
- (id<MTLCommandQueue>)newCommandQueueWithMaxCommandBufferCount:(NSUInteger)n
{
    return [[NVGMTLCommandQueue alloc] initWithDevice:self maxCommandBufferCount:n];
}


/* ---- buffers ------------------------------------------------------------------------------------------------------- */
static uint32_t storage_of(MTLResourceOptions o)
{
    switch ((o & MTLResourceStorageModeMask) >> MTLResourceStorageModeShift) {
    case MTLStorageModeShared: return NVG_STORAGE_SHARED;
    case MTLStorageModeManaged: return NVG_STORAGE_MANAGED;
    case MTLStorageModePrivate: return NVG_STORAGE_PRIVATE;
    default: return UINT32_MAX;   /* Memoryless: textures only */
    }
}
- (id<MTLBuffer>)newBufferWithLength:(NSUInteger)length options:(MTLResourceOptions)options
{
    uint32_t st = storage_of(options);
    if (!length || st == UINT32_MAX) { NVGMTLLog("newBufferWithLength:%lu options:0x%lx refused", (unsigned long)length, (unsigned long)options); return nil; }
    struct nvg_buffer *b = NULL;
    struct nvg_device *core = self.core;
    int r = core ? nvg_buffer_create(core, length, st, &b) : -1;
    if (r) { nvg_facade_flush("buffer refused"); NVGMTLLog("newBufferWithLength:%lu failed: %d", (unsigned long)length, r); return nil; }
    return [[NVGMTLBuffer alloc] initWithDevice:self buffer:b options:options];
}
- (MTLSizeAndAlign)heapBufferSizeAndAlignWithLength:(NSUInteger)length options:(MTLResourceOptions)options
{
    (void)options;
    uint64_t size = 0, align = 0;
    MTLSizeAndAlign sa = { 0, 0 };
    struct nvg_device *core = self.core;
    if (core && !nvg_buffer_requirements(core, length ? length : 1, &size, &align)) { sa.size = (NSUInteger)size; sa.align = (NSUInteger)align; }
    return sa;
}
- (id<MTLBuffer>)newBufferWithBytes:(const void *)bytes length:(NSUInteger)length options:(MTLResourceOptions)options
{
    uint32_t st = storage_of(options);
    if (st == NVG_STORAGE_PRIVATE) {
        /* Metal allows it (audit 15-dic M16): the bytes go through a Shared staging buffer and one blit on a queue of
         * the device's own, waited here, so the buffer holds them when it is returned, as on Apple's drivers */
        if (!bytes || !length) return nil;
        id<MTLBuffer> dst = [self newBufferWithLength:length options:options];
        id<MTLBuffer> src = dst ? [self newBufferWithBytes:bytes length:length options:MTLResourceStorageModeShared] : nil;
        if (!src) { NVGMTLLog("newBufferWithBytes (Private, %lu B): no buffer", (unsigned long)length); return nil; }
        static id<MTLCommandQueue> q; static dispatch_once_t once; static NVGMTLDevice *qdev;
        dispatch_once(&once, ^{ q = [self newCommandQueue]; qdev = self; });
        id<MTLCommandQueue> use = qdev == self ? q : [self newCommandQueue];
        id<MTLCommandBuffer> cb = [use commandBuffer];
        id<MTLBlitCommandEncoder> e = [cb blitCommandEncoder];
        if (!cb || !e) { NVGMTLLog("newBufferWithBytes (Private): no command buffer"); return nil; }
        [e copyFromBuffer:src sourceOffset:0 toBuffer:dst destinationOffset:0 size:length];
        [e endEncoding];
        [cb commit];
        [cb waitUntilCompleted];
        if (cb.status != MTLCommandBufferStatusCompleted) {
            NVGMTLLog("newBufferWithBytes (Private, %lu B): the copy failed: %s", (unsigned long)length,
                      cb.error.localizedDescription.UTF8String ?: "?");
            return nil;
        }
        return dst;
    }
    NVGMTLBuffer *b = (NVGMTLBuffer *)[self newBufferWithLength:length options:options];
    if (b) memcpy(b.contents, bytes, length);
    return b;
}

/* ---- libraries ----------------------------------------------------------------------------------------------------- */
- (id)appleLibraryWithData:(NSData *)data
{
    NSData *keep = data;
    dispatch_data_t d = dispatch_data_create(data.bytes, data.length, NULL, ^{ (void)keep; });
    struct objc_super sup = { self, [MTLIOAccelDevice class] };
    NSError *e = nil;
    id lib = ((id (*)(struct objc_super *, SEL, id, NSError **))objc_msgSendSuper)(&sup, @selector(newLibraryWithData:error:), d, &e);
    if (!lib) NVGMTLLog("Apple's library for reflection: %s", e ? e.localizedDescription.UTF8String : "nil");
    return lib;
}
- (id<MTLLibrary>)newLibraryWithData:(dispatch_data_t)data error:(NSError **)error
{ if (error) *error = nil;
    NSData *bytes = [NSData dataWithData:(NSData *)data];
    return [[NVGMTLLibrary alloc] initWithDevice:self data:bytes error:error];
}
- (id<MTLLibrary>)newLibraryWithURL:(NSURL *)url error:(NSError **)error
{ if (error) *error = nil;
    NSError *e = nil;
    /* a URL without a scheme (MetalFX: [NSURL URLWithString:path], description is the bare path) is a path to Apple's
     * Metal; NSData cannot open it (NSCocoaErrorDomain 256), so read it as a file URL (K1 0652 MetalFX: M35) */
    if (url && !url.scheme && url.path.length) url = [NSURL fileURLWithPath:url.path];
    NSData *d = [NSData dataWithContentsOfURL:url options:NSDataReadingMappedIfSafe error:&e];
    if (!d) { if (error) *error = e; return nil; }
    return [[NVGMTLLibrary alloc] initWithDevice:self data:d error:error];
}
- (id<MTLLibrary>)newLibraryWithFile:(NSString *)path error:(NSError **)error
{ if (error) *error = nil;
    return [self newLibraryWithURL:[NSURL fileURLWithPath:path] error:error];
}
- (id<MTLLibrary>)newDefaultLibraryWithBundle:(NSBundle *)bundle error:(NSError **)error
{ if (error) *error = nil;
    NSURL *u = [bundle URLForResource:@"default" withExtension:@"metallib"];
    if (!u) { if (error) *error = NVGMTLError(1, @"%@ has no default.metallib", bundle.bundlePath); return nil; }
    return [self newLibraryWithURL:u error:error];
}
- (id<MTLLibrary>)newDefaultLibrary { return [self newDefaultLibraryWithBundle:[NSBundle mainBundle] error:NULL]; }
/* Metal source: Apple's compiler (through _MTLDevice) makes the AIR; its container is what NVGMetal reads */
- (id<MTLLibrary>)newLibraryWithSource:(NSString *)source options:(MTLCompileOptions *)options error:(NSError **)error
{ if (error) *error = nil;
    NSString *refused = NVGMTLCompileOptionsRefusal(options);
    if (refused) { if (error) *error = NVGMTLError(MTLLibraryErrorUnsupported, @"newLibraryWithSource: %@", refused); return nil; }
    /* the dynamic libraries it links (M6) go to Apple's compiler, which resolves the source's extern functions from
     * each one's -airData (it refuses undefined symbols: vissum ronda 17); their code is linked in again at pipeline
     * creation (NVGMTLLinkFunction) */
    NSArray *dylibs = options.libraries;
    struct objc_super sup = { self, [MTLIOAccelDevice class] };
    id apple = nil;
    @try {
        apple = ((id (*)(struct objc_super *, SEL, id, id, NSError **))objc_msgSendSuper)(&sup, _cmd, source, options, error);
    } @catch (NSException *x) {
        if (error) *error = NVGMTLError(MTLLibraryErrorCompileFailure, @"newLibraryWithSource: Apple's compiler did not take the dynamic libraries: %@", x.reason);
        return nil;
    }
    if (!apple) return nil;
    SEL s = sel_registerName("libraryDataContents");
    if (![apple respondsToSelector:s]) {
        if (error) *error = NVGMTLError(2, @"Apple's library (%s) has no libraryDataContents", object_getClassName(apple));
        return nil;
    }
    NSData *container = ((id (*)(id, SEL))objc_msgSend)(apple, s);
    if (![container isKindOfClass:[NSData class]]) {
        if (error) *error = NVGMTLError(2, @"libraryDataContents is not data");
        return nil;
    }
    NVGMTLLibrary *lib = [[NVGMTLLibrary alloc] initWithDevice:self data:container error:error];
    NVGMTLShaderDumpLibrary(container, source);   /* NVG_SHADER_DUMP: the source beside its library */
    lib.appleLibrary = apple;   /* its reflection (CoreImage's CIKL kernels read arguments / returnType) */
    lib.dynamicLibraries = dylibs;
    if (options.libraryType == MTLLibraryTypeDynamic) lib.nvgInstallName = options.installName;
    return lib;
}
- (void)newLibraryWithSource:(NSString *)source options:(MTLCompileOptions *)options completionHandler:(MTLNewLibraryCompletionHandler)handler
{
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        NSError *e = nil;
        id<MTLLibrary> lib = [self newLibraryWithSource:source options:options error:&e];
        handler(lib, e);
    });
}

/* ---- compute pipelines --------------------------------------------------------------------------------------------- */
- (id<MTLComputePipelineState>)newComputePipelineStateWithFunction:(id<MTLFunction>)function error:(NSError **)error
{ if (error) *error = nil;
    return [self newComputePipelineStateWithFunction:function options:MTLPipelineOptionNone reflection:NULL error:error];
}
- (id<MTLComputePipelineState>)newComputePipelineStateWithFunction:(id<MTLFunction>)function options:(MTLPipelineOption)options
                                                        reflection:(MTLAutoreleasedComputePipelineReflection *)reflection
                                                             error:(NSError **)error
{ if (error) *error = nil;
    if (reflection) *reflection = nil;
    if (![(id)function isKindOfClass:[NVGMTLFunction class]]) {
        if (error) *error = NVGMTLError(3, @"function %@ is not one of this device's", function.name);
        return nil;
    }
    /* no archives here: with MTLPipelineOptionFailOnBinaryArchiveMiss every stage misses, as Metal does */
    NVGMTLArchiveScope as;
    if (!NVGMTLArchiveScopeBegin(&as, self, nil, options, error)) return nil;
    id<MTLComputePipelineState> p = NVGMTLMakeComputePipeline(self, (NVGMTLFunction *)function, nil, 0, error);
    NVGMTLArchiveScopeEnd(&as);
    /* BindingInfo and ArgumentInfo are the same bit; nil when air2nvvm gives no arguments */
    if (p && reflection && (options & MTLPipelineOptionBindingInfo))
        *reflection = NVGMTLArgsComputeReflection((NVGMTLFunction *)function, NULL);
    return p;
}
/* the two-argument form MetalFX's spatial scaler uses (MFX_Scale, MFX_Sharpen): MTLIOAccelDevice answers it with nil,
 * which became "computeFunction must not be nil" in MetalTest metalfx_spatial (K1 0652, M35) */
- (id<MTLComputePipelineState>)newComputePipelineStateWithDescriptor:(MTLComputePipelineDescriptor *)desc error:(NSError **)error
{ return [self newComputePipelineStateWithDescriptor:desc options:MTLPipelineOptionNone reflection:NULL error:error]; }
- (id<MTLComputePipelineState>)newComputePipelineStateWithDescriptor:(MTLComputePipelineDescriptor *)desc options:(MTLPipelineOption)options
                                                          reflection:(MTLAutoreleasedComputePipelineReflection *)reflection
                                                               error:(NSError **)error
{ if (error) *error = nil;
    if (reflection) *reflection = nil;
    id<MTLFunction> f = desc.computeFunction;
    if (![(id)f isKindOfClass:[NVGMTLFunction class]]) {
        if (error) *error = NVGMTLError(3, @"function %@ is not one of this device's", f.name);
        return nil;
    }
    NSString *refused = NVGMTLComputeLinkingRefusal(desc);
    /* stage-in (MTLStageInputOutputDescriptor): air2nvvm fetches each [[stage_in]] attribute from its buffer's layout
     * (--stage-in a:loc:format:offset:buffer, l:buffer:stride:step:rate, i:indexBuffer:indexType) */
    NSMutableString *si = [NSMutableString string];
    MTLStageInputOutputDescriptor *sd = desc.stageInputDescriptor;
    for (NSUInteger i = 0; sd && i < 31; i++) {
        MTLAttributeDescriptor *a = sd.attributes[i];
        if (a.format == MTLAttributeFormatInvalid) continue;
        [si appendFormat:@"a:%lu:%lu:%lu:%lu;", (unsigned long)i, (unsigned long)a.format, (unsigned long)a.offset, (unsigned long)a.bufferIndex];
    }
    if (si.length) {
        for (NSUInteger b = 0; b < 31; b++) {
            MTLBufferLayoutDescriptor *l = sd.layouts[b];
            if (!l.stride && l.stepFunction == MTLStepFunctionConstant) continue;
            if (l.stride == MTLBufferLayoutStrideDynamic) {   /* the encoder's attributeStride: a variant per stride (NVGMTLStageInVariant) */
                [si appendFormat:@"l:%lu:%%DYN%lu%%:%lu:%lu;", (unsigned long)b, (unsigned long)b, (unsigned long)l.stepFunction, (unsigned long)l.stepRate];
                continue;
            }
            [si appendFormat:@"l:%lu:%lu:%lu:%lu;", (unsigned long)b, (unsigned long)l.stride, (unsigned long)l.stepFunction, (unsigned long)l.stepRate];
        }
        [si appendFormat:@"i:%lu:%lu", (unsigned long)sd.indexBufferIndex, (unsigned long)sd.indexType];
    }
    if (refused) {
        if (error) *error = NVGMTLError(MTLLibraryErrorUnsupported, @"compute pipeline %@: %@", desc.label ?: f.name, refused);
        return nil;
    }
    /* the descriptor's binary archives first (package 7), then the app cache */
    NVGMTLArchiveScope as;
    if (!NVGMTLArchiveScopeBegin(&as, self, desc.binaryArchives, options, error)) return nil;
    NVGMTLFunction *lf = NVGMTLLinkFunction((NVGMTLFunction *)f, desc.linkedFunctions, desc.preloadedLibraries, error);
    const BOOL dyn = [si rangeOfString:@"%DYN"].location != NSNotFound;
    /* with dynamic strides the pipeline itself is built (and checked) with stride 0; each dispatch runs the variant of the
     * strides the encoder was given */
    id<MTLComputePipelineState> p = lf ? NVGMTLMakeComputePipelineStageIn(self, lf, desc.label, desc.maxTotalThreadsPerThreadgroup,
                                                                       dyn ? stage_in_with_strides(si, NULL) : si, error) : nil;
    if (p && dyn) NVGMTLStageInKeep(p, lf, desc.label, desc.maxTotalThreadsPerThreadgroup, si, desc.supportIndirectCommandBuffers);
    NVGMTLArchiveScopeEnd(&as);
    if (p) ((NVGMTLComputePipelineState *)p).supportIndirectCommandBuffers = desc.supportIndirectCommandBuffers;
    if (p && desc.supportIndirectCommandBuffers) [self nvgAddICBPipeline:p];   /* a candidate of GPU-encoded compute ICB executions */
    if (p) { NVGMTLSetTableFunctions(p, 0, desc.linkedFunctions); NVGMTLSetPipelineDescriptor(p, desc, options); }
    if (p && reflection && (options & MTLPipelineOptionBindingInfo))
        *reflection = NVGMTLArgsComputeReflection((NVGMTLFunction *)f, NULL);
    return p;
}
- (void)newComputePipelineStateWithFunction:(id<MTLFunction>)function completionHandler:(MTLNewComputePipelineStateCompletionHandler)handler
{
    NVGMTLCompileAsync(^{   /* NVGMTLPipelineCache.h: compile queue, handler on a global queue */
        NSError *e = nil;
        id<MTLComputePipelineState> p = [self newComputePipelineStateWithFunction:function error:&e];
        NVGMTLDeliver(^{ handler(p, e); });
    });
}

/* ---- everything else: logged once per selector, then Apple's base decides (or Metal's doesNotRecognize) ----------- */
- (BOOL)respondsToSelector:(SEL)s
{
    BOOL r = [super respondsToSelector:s];
    if (!r) {
        static NSMutableSet *seen; static dispatch_once_t once;
        dispatch_once(&once, ^{ seen = [NSMutableSet new]; });
        NSString *k = NSStringFromSelector(s);
        @synchronized(seen) { if (![seen containsObject:k]) { [seen addObject:k]; NVGMTLLog("device asked for -%s, which NVGMetal does not offer", s ? sel_getName(s) : "?"); } }
    }
    return r;
}
@end
