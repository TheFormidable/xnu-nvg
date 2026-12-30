/* SPDX-License-Identifier: GPL-3.0-only */
/* NVGMetal frontal, package 7 "caché de pipelines" (NVGMTLPipelineCache.h): the app's pipeline cache, MTLBinaryArchive,
 * pipeline creation with completion handlers, and the refusals of code linked across libraries.
 *
 * Every pipeline NVGMetal makes goes AIR -> NVVM (air2nvvm) -> NVIDIA's compiler -> S3 (nvg_shader). The pipeline cache
 * keeps each stage's NVuc and reflection, so a stage made once is neither translated nor compiled again: across the
 * app's launches (the app cache, always on) and wherever the app ships or builds an MTLBinaryArchive. A cached stage
 * is exactly the output of the same compile (nvg_shader_cache.h: key and identity), so nothing is assumed: on any
 * doubt (another NVGMetal build, other templates, another driver, a damaged file) it is a miss and the stage is
 * compiled. The pipeline itself (S3 keys, VkPipeline) is still made at every creation, from the cached NVuc. */
#include <stdatomic.h>
#import "NVGMTLInternal.h"
#import "NVGMTLPipelineCache.h"
#import <objc/runtime.h>
#import <objc/message.h>
#include <dlfcn.h>
#include <mach-o/loader.h>
#include <unistd.h>
#include "nvg_shader.h"
#include "nvg_shader_recipes.h"
#include "air2nvvm_api.h"
#include <string.h>
#include <time.h>

/* ==== the app cache ================================================================================================= */
/* the LC_UUID of the image that holds NVGMetal's compiler: it changes with every link of the bundle */
static BOOL image_uuid(const void *addr, uint8_t out[16])
{
    Dl_info di;
    if (!dladdr(addr, &di) || !di.dli_fbase) return NO;
    const struct mach_header_64 *h = di.dli_fbase;
    if (h->magic != MH_MAGIC_64) return NO;
    const uint8_t *p = (const uint8_t *)(h + 1);
    for (uint32_t i = 0; i < h->ncmds; i++) {
        const struct load_command *lc = (const struct load_command *)p;
        if (lc->cmd == LC_UUID) { memcpy(out, ((const struct uuid_command *)lc)->uuid, 16); return YES; }
        if (lc->cmdsize < sizeof *lc) return NO;
        p += lc->cmdsize;
    }
    return NO;
}

static NSString *app_id(void)
{
    NSString *b = [NSBundle mainBundle].bundleIdentifier;
    NSString *n = b.length ? b : [NSString stringWithUTF8String:getprogname()];
    NSMutableString *s = [NSMutableString stringWithCapacity:n.length];
    for (NSUInteger i = 0; i < n.length && i < 128; i++) {
        unichar c = [n characterAtIndex:i];
        BOOL ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' || c == '-' || c == '_';
        [s appendFormat:@"%C", (unichar)(ok ? c : '_')];
    }
    return s.length && ![s isEqualToString:@"."] && ![s isEqualToString:@".."] ? s : @"_";
}

/* where NVGMetal's caches go: the first folder that takes a real write (access(W_OK) says yes for folders a sandbox then
 * refuses). Chromium's GPU sandbox allows $TMPDIR/TemporaryItems, not the user cache folder; without it every GPU process
 * compiled all of its pipelines again. */
NSString *NVGMTLCacheBase(void)
{
    static NSString *base;
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        NSMutableArray<NSString *> *c = [NSMutableArray array];
        char ucd[PATH_MAX];
        const size_t n = confstr(_CS_DARWIN_USER_CACHE_DIR, ucd, sizeof ucd);
        if (n && n <= sizeof ucd) [c addObject:[NSString stringWithUTF8String:ucd]];
        [c addObject:[NSTemporaryDirectory() stringByAppendingPathComponent:@"TemporaryItems"]];
        for (NSString *d in c) {
            NSString *dir = [d stringByAppendingPathComponent:@"com.theformidable.nvgmetal"];
            if (![[NSFileManager defaultManager] createDirectoryAtPath:dir withIntermediateDirectories:YES attributes:nil error:NULL]) continue;
            char probe[PATH_MAX];
            if ((size_t)snprintf(probe, sizeof probe, "%s/.probe.XXXXXX", dir.fileSystemRepresentation) >= sizeof probe) continue;
            const int fd = mkstemp(probe);
            if (fd < 0) continue;
            close(fd);
            unlink(probe);
            base = dir;
            return;
        }
    });
    return base;
}

struct nvg_shader_cache *NVGMTLAppCacheOpen(const struct nvg_device_caps *caps, NSString *templates, NSString *dp_templates,
                                            NSString *compute_layout, struct nvg_sc_id *identity, BOOL *has_identity)
{
    *has_identity = NO;
    uint8_t uuid[16];
    if (!image_uuid((const void *)nvg_shader_function_info, uuid)) {
        NVGMTLLog("pipeline cache off: NVGMetal's image has no LC_UUID (nothing tells its builds apart)");
        return NULL;
    }
    if (nvg_shader_cache_identity(uuid, sizeof uuid, templates.fileSystemRepresentation, dp_templates.fileSystemRepresentation,
                                  compute_layout ? compute_layout.fileSystemRepresentation : NULL,
                                  (caps->tess_layout ? 1u : 0u) | (caps->texel_buffers ? 2u : 0u), caps->props.vendorID,
                                  caps->props.deviceID, caps->props.driverVersion, caps->props.pipelineCacheUUID, identity)) {
        NVGMTLLog("pipeline cache off: the bundle's resources could not be read");
        return NULL;
    }
    *has_identity = YES;
    NSString *root = NVGMTLCacheBase();
    if (!root) { NVGMTLLog("pipeline cache off: no writable cache directory"); return NULL; }
    NSString *base = [[root stringByAppendingPathComponent:@"pipelines"] stringByAppendingPathComponent:app_id()];
    char app[PATH_MAX];
    if (nvg_shader_cache_app_dir(base.fileSystemRepresentation, identity, app, sizeof app)) {
        NVGMTLLog("pipeline cache off: cannot make %s", base.UTF8String);
        return NULL;
    }
    struct nvg_shader_cache *c = nvg_shader_cache_create(identity, app, 0);
    if (!c) { NVGMTLLog("pipeline cache off: cannot open %s", app); return NULL; }
    struct nvg_sc_stats st;
    nvg_shader_cache_stats(c, &st);
    NVGMTLLog("pipeline cache %s: %llu KiB", app, (unsigned long long)(st.bytes >> 10));
    return c;
}

/* ==== recipes (D1) =================================================================================================== */
static struct nvg_recipes *recipes;   /* one journal per process, kept for its life */
static NSString *recipes_path(void)
{
    NSString *root = NVGMTLCacheBase();
    if (!root) return nil;
    return [[[root stringByAppendingPathComponent:@"pipelines"] stringByAppendingPathComponent:app_id()]
            stringByAppendingPathComponent:@"recipes.nvgrc"];
}
/* the app's own compiles go first: after each recipe the lock is left free for a moment */
static void warm_lock(void) { NVGMTLCompileLock(); }
static void warm_unlock(void) { NVGMTLCompileUnlock(); usleep(1000); }
/* exit() must not tear the compiler down under the warm-up: it stops after the recipe in hand and the exit waits for it */
static atomic_bool warm_exiting;
static dispatch_group_t warm_group;
static void warm_exit(void)
{
    atomic_store(&warm_exiting, true);
    dispatch_group_wait(warm_group, dispatch_time(DISPATCH_TIME_NOW, 10 * (int64_t)NSEC_PER_SEC));
}
static int warm_stop(void *ctx)
{
    /* again once the first translation has built the compiler's lazy statics: the last registered handler runs first */
    if ((*(unsigned *)ctx)++ == 1) atexit(warm_exit);
    return atomic_load(&warm_exiting);
}
void NVGMTLRecipesStart(id device, struct nvg_shader *shader)
{
    static dispatch_once_t once;
    static NSString *path;
    dispatch_once(&once, ^{
        path = recipes_path();
        if (path && (recipes = nvg_recipes_open(path.fileSystemRepresentation)))
            NVGMTLLog("pipeline recipes %s: %u", path.UTF8String, nvg_recipes_count(recipes));
        else NVGMTLLog("pipeline recipes off: %s cannot be opened", path ? path.UTF8String : "the user cache directory");
    });
    if (!recipes) return;
    nvg_shader_on_compiled(shader, nvg_recipes_note, recipes);
    if (!nvg_recipes_count(recipes)) return;
    static dispatch_once_t at_exit;
    dispatch_once(&at_exit, ^{ warm_group = dispatch_group_create(); atexit(warm_exit); });
    dispatch_group_async(warm_group, dispatch_get_global_queue(QOS_CLASS_UTILITY, 0), ^{
        id keep = device;   /* the shader is the device's: it stays until the warm-up is done */
        const uint64_t t0 = clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
        struct nvg_recipes_warm_stats st;
        unsigned seen = 0;
        if (nvg_recipes_warm(path.fileSystemRepresentation, shader, warm_lock, warm_unlock, warm_stop, &seen, &st))
            NVGMTLLog("pipeline recipes: %s cannot be read", path.UTF8String);
        else
            NVGMTLLog("pipeline recipes: %u of %u ready in %.0f ms (%u refused, %u of another build)", st.done, st.recipes,
                      (double)(clock_gettime_nsec_np(CLOCK_UPTIME_RAW) - t0) / 1e6, st.failed, st.skipped);
        (void)keep;
    });
}

/* ==== archives ======================================================================================================= */
static NSError *archive_error(MTLBinaryArchiveError code, NSString *fmt, ...) NS_FORMAT_FUNCTION(2, 3);
static NSError *archive_error(MTLBinaryArchiveError code, NSString *fmt, ...)
{
    va_list a; va_start(a, fmt);
    NSString *s = [[NSString alloc] initWithFormat:fmt arguments:a];
    va_end(a);
    NVGMTLLog("binary archive: %s", s.UTF8String);
    return [NSError errorWithDomain:MTLBinaryArchiveDomain code:code userInfo:@{ NSLocalizedDescriptionKey: s }];
}

@implementation NVGMTLBinaryArchive {
    NVGMTLDevice *_device;
    struct nvg_shader_cache *_c;
    NSString *_label;
    BOOL _foreign;
}
@synthesize label = _label;

- (instancetype)initWithDevice:(NVGMTLDevice *)device descriptor:(MTLBinaryArchiveDescriptor *)d error:(NSError **)error
{ if (error) *error = nil;
    if (!(self = [super init])) return nil;
    _device = device;
    const struct nvg_sc_id *id = device.pipelineCacheIdentity;
    if (!id) {
        if (error) *error = archive_error(MTLBinaryArchiveErrorInternalError, @"no identity for this NVGMetal build (see the device's log)");
        return nil;
    }
    if (!(_c = nvg_shader_cache_create(id, NULL, 0))) {
        if (error) *error = archive_error(MTLBinaryArchiveErrorInternalError, @"no memory");
        return nil;
    }
    if (!d.url) return self;
    NSError *e = nil;
    NSData *data = [NSData dataWithContentsOfURL:d.url options:NSDataReadingMappedIfSafe error:&e];
    if (!data) {
        if (error) *error = archive_error(MTLBinaryArchiveErrorInvalidFile, @"%@: %@", d.url.path, e.localizedDescription);
        return nil;
    }
    /* an archive of another maker (RenderBox's /System/Library/PrivateFrameworks/RenderBox.framework/Resources/archive.metallib
     * is Apple's GPU format): a real driver of another GPU takes it as sound with nothing usable, every lookup misses and
     * the pipelines are compiled; an error here made RenderBox hit a precondition failure, and ControlCenter's Xid 69
     * followed (K1 12-dic 12:06). Only an archive that says it is ours and is damaged is an error. */
    if (data.length < 8 || memcmp(data.bytes, "NVGMBA01", 8)) {
        NVGMTLLog("binary archive %s: not an NVGMetal archive (another maker's): taken as empty, its pipelines are compiled", d.url.path.UTF8String);
        _foreign = YES;
        return self;
    }
    switch (nvg_shader_cache_load(_c, data.bytes, data.length)) {
    case NVG_SC_OK: break;
    case NVG_SC_STALE:   /* sound, but made by another NVGMetal build, other templates or another driver: every lookup
                            misses (as an archive of another GPU does), and add* fills it again */
        NVGMTLLog("binary archive %s: made for another NVGMetal build or driver; its pipelines are compiled again", d.url.path.UTF8String);
        break;
    case NVG_SC_NO_MEMORY:
        if (error) *error = archive_error(MTLBinaryArchiveErrorInternalError, @"%@: no memory", d.url.path);
        return nil;
    default:
        if (error) *error = archive_error(MTLBinaryArchiveErrorInvalidFile, @"%@ is not an NVGMetal binary archive, or it is damaged", d.url.path);
        return nil;
    }
    return self;
}
- (void)dealloc { nvg_shader_cache_destroy(_c); }
- (struct nvg_shader_cache *)core { return _c; }
- (BOOL)foreign { return _foreign; }
- (id<MTLDevice>)device { return _device; }

/* add*: the pipeline is made as the app would make it (the same compile, so the archive holds exactly what a creation
 * looks up), with this archive recording every stage; the pipeline object is then dropped */
- (BOOL)addComputePipelineFunctionsWithDescriptor:(MTLComputePipelineDescriptor *)d error:(NSError **)error
{ if (error) *error = nil;
    NVGMTLArchiveScope s = { { NULL, 0, _c, 0, NULL }, NULL };
    nvg_shader_scope_push(&s.sc);
    id<MTLComputePipelineState> p = [_device newComputePipelineStateWithDescriptor:d options:MTLPipelineOptionNone reflection:NULL error:error];
    nvg_shader_scope_pop(&s.sc);
    return p != nil;
}
- (BOOL)addRenderPipelineFunctionsWithDescriptor:(MTLRenderPipelineDescriptor *)d error:(NSError **)error
{ if (error) *error = nil;
    NVGMTLArchiveScope s = { { NULL, 0, _c, 0, NULL }, NULL };
    nvg_shader_scope_push(&s.sc);
    id<MTLRenderPipelineState> p = [_device newRenderPipelineStateWithDescriptor:d error:error];
    nvg_shader_scope_pop(&s.sc);
    return p != nil;
}
- (BOOL)addMeshRenderPipelineFunctionsWithDescriptor:(MTLMeshRenderPipelineDescriptor *)d error:(NSError **)error
{ if (error) *error = nil;
    NVGMTLArchiveScope s = { { NULL, 0, _c, 0, NULL }, NULL };
    nvg_shader_scope_push(&s.sc);
    id<MTLRenderPipelineState> p = [_device newRenderPipelineStateWithMeshDescriptor:d options:MTLPipelineOptionNone reflection:NULL error:error];
    nvg_shader_scope_pop(&s.sc);
    return p != nil;
}
- (BOOL)addTileRenderPipelineFunctionsWithDescriptor:(MTLTileRenderPipelineDescriptor *)d error:(NSError **)error
{ if (error) *error = nil;
    if (error) *error = archive_error(MTLBinaryArchiveErrorCompilationFailure, @"tile pipeline %@: tile memory is not supported", d.label ?: @"");
    return NO;
}
- (BOOL)addFunctionWithDescriptor:(MTLFunctionDescriptor *)d library:(id<MTLLibrary>)library error:(NSError **)error
{ if (error) *error = nil;
    /* M5: a binary function is linked into each pipeline that lists it (its AIR, NVGMTLLinkFunction): the archive keeps
     * the pipelines, which hold it, and nothing for the function alone */
    (void)library;
    NVGMTLLog("binary archive: function %s kept as its AIR (linked at pipeline creation)", (d.name ?: @"").UTF8String);
    return YES;
}
- (BOOL)addLibraryWithDescriptor:(MTLStitchedLibraryDescriptor *)d error:(NSError **)error
{ if (error) *error = nil;
    (void)d;
    if (error) *error = archive_error(MTLBinaryArchiveErrorCompilationFailure, @"stitched libraries are not supported (their functions "
                                      "are visible functions, called through function pointers, which NVGMetal does not offer)");
    return NO;
}
- (BOOL)serializeToURL:(NSURL *)url error:(NSError **)error
{ if (error) *error = nil;
    size_t n = nvg_shader_cache_serialize(_c, NULL, 0);
    NSMutableData *data = [NSMutableData dataWithLength:n];
    /* entries added between the two calls make the second one refuse (size): measured again then */
    for (int i = 0; data && nvg_shader_cache_serialize(_c, data.mutableBytes, data.length) != data.length && i < 4; i++)
        data = [NSMutableData dataWithLength:nvg_shader_cache_serialize(_c, NULL, 0)];
    if (!data || nvg_shader_cache_serialize(_c, NULL, 0) != data.length) {
        if (error) *error = archive_error(MTLBinaryArchiveErrorInternalError, @"serialize: no memory, or the archive kept changing");
        return NO;
    }
    NSError *e = nil;
    if (![data writeToURL:url options:NSDataWritingAtomic error:&e]) {
        if (error) *error = archive_error(MTLBinaryArchiveErrorInternalError, @"%@: %@", url.path, e.localizedDescription);
        return NO;
    }
    return YES;
}
@end

BOOL NVGMTLArchiveScopeBegin(NVGMTLArchiveScope *s, id<MTLDevice> device, NSArray<id<MTLBinaryArchive>> *archives,
                             MTLPipelineOption options, NSError **error)
{
    memset(s, 0, sizeof *s);
    NSUInteger n = archives.count;
    if (n && !(s->arr = calloc(n, sizeof *s->arr))) {
        if (error) *error = NVGMTLError(MTLLibraryErrorInternal, @"binary archives: no memory");
        return NO;
    }
    BOOL foreign = NO;
    for (NSUInteger i = 0; i < n; i++) {
        id a = archives[i];
        if (![a isKindOfClass:[NVGMTLBinaryArchive class]] || ((NVGMTLBinaryArchive *)a).device != device) {
            if (error) *error = NVGMTLError(MTLLibraryErrorUnsupported, @"binary archive %lu (%s) is not one of this device's",
                                            (unsigned long)i, object_getClassName(a));
            free(s->arr); s->arr = NULL;
            return NO;
        }
        s->arr[i] = ((NVGMTLBinaryArchive *)a).core;
        if (((NVGMTLBinaryArchive *)a).foreign) foreign = YES;
    }
    s->sc.archives = s->arr;
    s->sc.n_archives = (unsigned)n;
    /* another maker's archive was built to hold these pipelines for that maker's GPU: it was taken as empty, so a miss in it
     * cannot fail the pipeline (RenderBox asks FailOnBinaryArchiveMiss and would draw nothing) */
    s->sc.fail_on_miss = !foreign && (options & MTLPipelineOptionFailOnBinaryArchiveMiss) != 0;
    nvg_shader_scope_push(&s->sc);
    return YES;
}

void NVGMTLArchiveScopeEnd(NVGMTLArchiveScope *s)
{
    nvg_shader_scope_pop(&s->sc);
    free(s->arr);
    s->arr = NULL;
}

/* ==== asynchronous creation =========================================================================================== */
/* Varias a la vez, con tope de la mitad de los procesadores lógicos (los núcleos físicos): Metal ya admite crear pipelines
 * desde varios hilos, así que el camino síncrono es el mismo. NVG_COMPILE_JOBS=1 vuelve a una sola. */
static NSOperationQueue *compile_queue(void)
{
    static NSOperationQueue *q;
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        const char *e = getenv("NVG_COMPILE_JOBS");
        const long n = e && atoi(e) > 0 ? atoi(e) : (long)(NSProcessInfo.processInfo.activeProcessorCount / 2);
        q = [NSOperationQueue new];
        q.name = @"com.theformidable.nvgmetal.compile";
        q.qualityOfService = NSQualityOfServiceUserInitiated;
        q.maxConcurrentOperationCount = n > 1 ? n : 1;
    });
    return q;
}
void NVGMTLCompileAsync(dispatch_block_t work)
{
    [compile_queue() addOperationWithBlock:^{ @autoreleasepool { work(); } }];
}
void NVGMTLDeliver(dispatch_block_t handler)
{
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{ @autoreleasepool { handler(); } });
}

/* ==== refusals of linked code ========================================================================================= */
/* functions and privateFunctions are linked into the stage's AIR (NVGMTLLinkFunction: a direct call to an extern
 * function); binary functions and groups exist only for calls through function pointers, which are not supported */
static NSString *linked_refusal(MTLLinkedFunctions *l, NSString *stage)
{
    if (!l) return nil;
    /* functions and binaryFunctions are linked in (table calls: NVGMTLFunctionTables.m); groups only say which of them a
     * call site may reach, which the switch over all of them already covers */
    for (id<MTLFunction> f in [[(l.functions ?: @[]) arrayByAddingObjectsFromArray:l.binaryFunctions ?: @[]] arrayByAddingObjectsFromArray:l.privateFunctions ?: @[]])
        if (![(id)f isKindOfClass:[NVGMTLFunction class]])
            return [NSString stringWithFormat:@"%@linked function %@ is not one of this device's", stage, f.name];
    return nil;
}
/* a dynamic library's functions (M6): every function of each, the descriptor's preloadedLibraries and the ones the
 * function's library was compiled against; air2nvvm_link takes only what the module calls */
static NSString *dylib_refusal(NSArray *libs, NSString *stage)
{
    for (id l in libs)
        if (![l isKindOfClass:[NVGMTLDynamicLibrary class]])
            return [NSString stringWithFormat:@"%@preloaded library %@ is not one of this device's dynamic libraries", stage, [l installName]];
    return nil;
}
NVGMTLFunction *NVGMTLLinkFunction(NVGMTLFunction *f, MTLLinkedFunctions *l, NSArray *preloaded, NSError **error)
{
    if (!f) return f;
    NSMutableArray<NSData *> *air = [NSMutableArray array];
    /* the order is the tables' ids (functions, then binaryFunctions: NVGMTLSetTableFunctions), then the private ones */
    NSMutableArray<NSString *> *called = [NSMutableArray array];   /* the name each is called by: its specializedName, or "" */
    for (id<MTLFunction> g in [[(l.functions ?: @[]) arrayByAddingObjectsFromArray:l.binaryFunctions ?: @[]] arrayByAddingObjectsFromArray:l.privateFunctions ?: @[]]) {
        [air addObject:((NVGMTLFunction *)g).air];
        [called addObject:((NVGMTLFunction *)g).specializedName ?: @""];
    }
    NSMutableArray *libs = [NSMutableArray arrayWithArray:preloaded ?: @[]];
    for (id d in f.nvgLibrary.dynamicLibraries) if (![libs containsObject:d]) [libs addObject:d];
    for (NVGMTLDynamicLibrary *d in libs) [air addObjectsFromArray:d.library.allFunctionAIR];
    if (!air.count) return f;
    size_t n = air.count;
    const void **mods = calloc(n, sizeof *mods); size_t *lens = calloc(n, sizeof *lens);
    const char **names = calloc(n, sizeof *names);
    if (!mods || !lens || !names) { free(mods); free(lens); free(names); if (error) *error = NVGMTLError(MTLLibraryErrorInternal, @"out of memory"); return nil; }
    for (size_t i = 0; i < n; i++) {
        mods[i] = air[i].bytes; lens[i] = air[i].length;
        if (i < called.count && called[i].length) names[i] = called[i].UTF8String;
    }
    uint8_t *out = NULL; size_t len = 0; char *e = NULL;
    int r = air2nvvm_link(f.air.bytes, f.air.length, f.name.UTF8String, mods, lens, names, (int)n, &out, &len, &e);
    free(mods); free(lens); free(names);
    if (r != AIR2NVVM_OK) {
        if (error) *error = NVGMTLError(MTLLibraryErrorCompileFailure, @"%@: linking %lu function(s) of %lu dynamic librar(ies): %s",
                                        f.name, (unsigned long)n, (unsigned long)libs.count, e ? e : "failed");
        free(e); return nil;
    }
    NVGMTLLog("%s: %lu function(s) linked into its AIR (%lu dynamic librar(ies))", f.name.UTF8String, (unsigned long)n, (unsigned long)libs.count);
    return [f copyWithAir:[NSData dataWithBytesNoCopy:out length:len freeWhenDone:YES]];
}

NSString *NVGMTLComputeLinkingRefusal(MTLComputePipelineDescriptor *d)
{
    NSString *r = linked_refusal(d.linkedFunctions, @"");
    if (!r) r = dylib_refusal(d.preloadedLibraries, @"");
    return r;
}

NSString *NVGMTLRenderLinkingRefusal(MTLRenderPipelineDescriptor *d)
{
    NSString *r = linked_refusal(d.vertexLinkedFunctions, @"vertex ");
    if (!r) r = linked_refusal(d.fragmentLinkedFunctions, @"fragment ");
    if (!r) r = dylib_refusal(d.vertexPreloadedLibraries, @"vertex ");
    if (!r) r = dylib_refusal(d.fragmentPreloadedLibraries, @"fragment ");
    return r;
}

NSString *NVGMTLMeshLinkingRefusal(MTLMeshRenderPipelineDescriptor *d)
{
    NSString *r = linked_refusal(d.objectLinkedFunctions, @"object ");
    if (!r) r = linked_refusal(d.meshLinkedFunctions, @"mesh ");
    if (!r) r = linked_refusal(d.fragmentLinkedFunctions, @"fragment ");
    return r;
}

NSString *NVGMTLTileLinkingRefusal(MTLTileRenderPipelineDescriptor *d)
{
    NSString *r = linked_refusal(d.linkedFunctions, @"tile ");
    if (!r) if (@available(macOS 12.0, *)) r = dylib_refusal(d.preloadedLibraries, @"tile ");
    return r;
}

NSString *NVGMTLCompileOptionsRefusal(MTLCompileOptions *o)
{
    if (!o) return nil;
    for (id l in o.libraries)
        if (![l isKindOfClass:[NVGMTLDynamicLibrary class]])
            return [NSString stringWithFormat:@"the source links %@, which is not one of this device's dynamic libraries", [l installName]];
    if (o.libraryType == MTLLibraryTypeDynamic && !o.installName.length)
        return @"MTLLibraryTypeDynamic needs an installName";
    return nil;
}

/* ==== the device ======================================================================================================= */
@implementation NVGMTLDevice (PipelineCache)
- (id<MTLBinaryArchive>)newBinaryArchiveWithDescriptor:(MTLBinaryArchiveDescriptor *)d error:(NSError **)error
{ if (error) *error = nil;
    return [[NVGMTLBinaryArchive alloc] initWithDevice:self descriptor:d error:error];
}

/* said as it is: one compile at a time, or with NVG_COMPILE_PARALLEL=1 (NVGMTLCompileLock) two, every core when the app asks
 * to maximize */
- (NSUInteger)maximumConcurrentCompilationTaskCount
{
    if (!NVGMTLCompileParallel()) return 1;
    if (!self.shouldMaximizeConcurrentCompilation) return 2;
    const NSUInteger n = NSProcessInfo.processInfo.activeProcessorCount;
    return n > 1 ? n : 1;
}
- (BOOL)shouldMaximizeConcurrentCompilation
{
    NSNumber *v = objc_getAssociatedObject(self, @selector(shouldMaximizeConcurrentCompilation));
    return v.boolValue;
}
- (void)setShouldMaximizeConcurrentCompilation:(BOOL)v
{
    objc_setAssociatedObject(self, @selector(shouldMaximizeConcurrentCompilation), @(v), OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    if (v) NVGMTLLogOnce("shouldMaximizeConcurrentCompilation: NVGMetal compiles one pipeline at a time (maximumConcurrentCompilationTaskCount is 1)", nil);
}

- (void)newComputePipelineStateWithFunction:(id<MTLFunction>)function options:(MTLPipelineOption)options
                          completionHandler:(MTLNewComputePipelineStateWithReflectionCompletionHandler)handler
{
    NVGMTLCompileAsync(^{
        NSError *e = nil;
        MTLAutoreleasedComputePipelineReflection r = nil;
        id<MTLComputePipelineState> p = [self newComputePipelineStateWithFunction:function options:options reflection:&r error:&e];
        MTLComputePipelineReflection *refl = r;
        NVGMTLDeliver(^{ handler(p, refl, e); });
    });
}
- (void)newComputePipelineStateWithDescriptor:(MTLComputePipelineDescriptor *)d options:(MTLPipelineOption)options
                            completionHandler:(MTLNewComputePipelineStateWithReflectionCompletionHandler)handler
{
    MTLComputePipelineDescriptor *dc = [d copy];
    NVGMTLCompileAsync(^{
        NSError *e = nil;
        MTLAutoreleasedComputePipelineReflection r = nil;
        id<MTLComputePipelineState> p = [self newComputePipelineStateWithDescriptor:dc options:options reflection:&r error:&e];
        MTLComputePipelineReflection *refl = r;
        NVGMTLDeliver(^{ handler(p, refl, e); });
    });
}
- (void)newRenderPipelineStateWithTileDescriptor:(MTLTileRenderPipelineDescriptor *)d options:(MTLPipelineOption)options
                               completionHandler:(MTLNewRenderPipelineStateWithReflectionCompletionHandler)handler
{
    MTLTileRenderPipelineDescriptor *dc = [d copy];
    NVGMTLCompileAsync(^{
        NSError *e = nil;
        id<MTLRenderPipelineState> p = [self newRenderPipelineStateWithTileDescriptor:dc options:options reflection:NULL error:&e];
        NVGMTLDeliver(^{ handler(p, nil, e); });
    });
}
- (void)newRenderPipelineStateWithMeshDescriptor:(MTLMeshRenderPipelineDescriptor *)d options:(MTLPipelineOption)options
                               completionHandler:(MTLNewRenderPipelineStateWithReflectionCompletionHandler)handler
{
    MTLMeshRenderPipelineDescriptor *dc = [d copy];
    NVGMTLCompileAsync(^{
        NSError *e = nil;
        id<MTLRenderPipelineState> p = [self newRenderPipelineStateWithMeshDescriptor:dc options:options reflection:NULL error:&e];
        NVGMTLDeliver(^{ handler(p, nil, e); });
    });
}

/* ---- stitched and linked libraries (CoreImage's kernels, K1 14-dic: Preview drew grey) --------------------------------
 * Stitching and CoreImage's filter linking are front-end work on AIR: Apple's own stitcher (the base class) does it, on
 * Apple's twins of our functions (same container), and the AIR container it makes is read as any other library, so its
 * functions go through AIR -> NVVM like every other. As the reference driver does it. */
static NSArray *apple_functions(NSArray *fns, const char *what, NSError **error)
{
    NSMutableArray *out = [NSMutableArray arrayWithCapacity:fns.count];
    for (id f in fns) {
        if (![f isKindOfClass:[NVGMTLFunction class]]) { [out addObject:f]; continue; }
        id a = [(NVGMTLFunction *)f appleTwin];
        if (!a) {
            NVGMTLLog("%s: no Apple twin for function %s: refused rather than handing Apple's stitcher a function it cannot read",
                      what, ((NVGMTLFunction *)f).name.UTF8String);
            if (error) *error = NVGMTLError(MTLLibraryErrorUnsupported, @"%s: function %@ has no Apple twin", what, ((NVGMTLFunction *)f).name);
            return nil;
        }
        [out addObject:a];
    }
    return out;
}
- (id<MTLLibrary>)bridgeAppleLibrary:(id)apple what:(const char *)what error:(NSError **)error
{
    if (!apple) return nil;
    if ([apple isKindOfClass:[NVGMTLLibrary class]]) return apple;
    SEL s = sel_registerName("libraryDataContents");
    NSData *c = [apple respondsToSelector:s] ? ((id (*)(id, SEL))objc_msgSend)(apple, s) : nil;
    if (![c isKindOfClass:[NSData class]] || c.length < 4) {
        if (error) *error = NVGMTLError(2, @"%s: Apple's library (%s) gives no container", what, object_getClassName(apple));
        return nil;
    }
    NVGMTLLibrary *lib = [[NVGMTLLibrary alloc] initWithDevice:self data:c error:error];
    if (lib) lib.appleLibrary = apple;
    NVGMTLLog("%s: Apple's %s (%lu B container) -> %s", what, object_getClassName(apple), (unsigned long)c.length, lib ? "ours" : "refused");
    return lib;
}
- (id<MTLLibrary>)newLibraryWithStitchedDescriptor:(MTLStitchedLibraryDescriptor *)d error:(NSError **)error
{ if (error) *error = nil;
    if (![MTLIOAccelDevice instancesRespondToSelector:_cmd]) {
        if (error) *error = NVGMTLError(MTLLibraryErrorUnsupported, @"stitched libraries: Metal's base device has no stitcher");
        return nil;
    }
    MTLStitchedLibraryDescriptor *send = d;
    if (d.functions.count) {
        NSArray *af = apple_functions(d.functions, "newLibraryWithStitchedDescriptor", error);
        if (!af) return nil;
        send = [d copy];
        send.functions = af;
    }
    struct objc_super sup = { self, [MTLIOAccelDevice class] };
    id apple = ((id (*)(struct objc_super *, SEL, id, NSError **))objc_msgSendSuper)(&sup, _cmd, send, error);
    if (!apple) { NVGMTLLog("newLibraryWithStitchedDescriptor: Apple's stitcher: %s", error && *error ? (*error).localizedDescription.UTF8String : "nil"); return nil; }
    return [self bridgeAppleLibrary:apple what:"newLibraryWithStitchedDescriptor" error:error];
}
- (id<MTLLibrary>)newLibraryWithDAG:(NSString *)dag functions:(NSArray *)fns error:(NSError **)error
{ if (error) *error = nil;
    if (![MTLIOAccelDevice instancesRespondToSelector:_cmd]) {
        if (error) *error = NVGMTLError(MTLLibraryErrorUnsupported, @"newLibraryWithDAG: Metal's base device has no stitcher");
        return nil;
    }
    NSArray *af = apple_functions(fns, "newLibraryWithDAG", error);
    if (!af) return nil;
    struct objc_super sup = { self, [MTLIOAccelDevice class] };
    id apple = ((id (*)(struct objc_super *, SEL, id, id, NSError **))objc_msgSendSuper)(&sup, _cmd, dag, af, error);
    if (!apple) { NVGMTLLog("newLibraryWithDAG: Apple's stitcher: %s", error && *error ? (*error).localizedDescription.UTF8String : "nil"); return nil; }
    return [self bridgeAppleLibrary:apple what:"newLibraryWithDAG" error:error];
}
- (id)linkCI:(SEL)s functions:(id)fns info:(const void *)info error:(NSError **)error
{ if (error) *error = nil;
    if (![MTLIOAccelDevice instancesRespondToSelector:s]) {
        if (error) *error = NVGMTLError(MTLLibraryErrorUnsupported, @"%s: Metal's base device has no linker", sel_getName(s));
        return nil;
    }
    id send = fns;
    if ([fns isKindOfClass:[NSArray class]]) { send = apple_functions(fns, sel_getName(s), error); if (!send) return nil; }
    struct objc_super sup = { self, [MTLIOAccelDevice class] };
    id apple = ((id (*)(struct objc_super *, SEL, id, const void *, NSError **))objc_msgSendSuper)(&sup, s, send, info, error);
    if (!apple) { NVGMTLLog("%s: Apple's linker: %s", sel_getName(s), error && *error ? (*error).localizedDescription.UTF8String : "nil"); return nil; }
    return [self bridgeAppleLibrary:apple what:sel_getName(s) error:error];
}
- (id)newLibraryWithImageFilterFunctionsSPI:(id)fns imageFilterFunctionInfo:(const void *)info error:(NSError **)error
{ return [self linkCI:_cmd functions:fns info:info error:error]; }
- (id)newLibraryWithCIFilters:(id)fns imageFilterFunctionInfo:(const void *)info error:(NSError **)error
{ return [self linkCI:_cmd functions:fns info:info error:error]; }
- (id<MTLLibrary>)newLibraryWithStitchedDescriptorSPI:(id)d error:(NSError **)error
{ return [self newLibraryWithStitchedDescriptor:d error:error]; }
- (void)newLibraryWithStitchedDescriptor:(MTLStitchedLibraryDescriptor *)d completionHandler:(MTLNewLibraryCompletionHandler)handler
{
    NSError *e = nil;
    id<MTLLibrary> l = [self newLibraryWithStitchedDescriptor:d error:&e];
    NVGMTLDeliver(^{ handler(l, e); });
}
@end

/* ==== the library ====================================================================================================== */
@implementation NVGMTLLibrary (PipelineCache)
- (void)newFunctionWithDescriptor:(MTLFunctionDescriptor *)d completionHandler:(void (^)(id<MTLFunction>, NSError *))handler
{
    NSError *e = nil;
    id<MTLFunction> f = [self newFunctionWithDescriptor:d error:&e];   /* reads the container only: nothing is compiled here */
    NVGMTLDeliver(^{ handler(f, e); });
}
- (id<MTLFunction>)newIntersectionFunctionWithDescriptor:(MTLIntersectionFunctionDescriptor *)d error:(NSError **)error
{ if (error) *error = nil;
    if (error) *error = NVGMTLError(MTLLibraryErrorUnsupported, @"intersection function %@: ray tracing is not supported", d.name ?: @"");
    return nil;
}
- (void)newIntersectionFunctionWithDescriptor:(MTLIntersectionFunctionDescriptor *)d
                            completionHandler:(void (^)(id<MTLFunction>, NSError *))handler
{
    NSError *e = nil;
    id<MTLFunction> f = [self newIntersectionFunctionWithDescriptor:d error:&e];
    NVGMTLDeliver(^{ handler(f, e); });
}
@end
