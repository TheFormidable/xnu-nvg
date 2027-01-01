/* SPDX-License-Identifier: GPL-3.0-only */
/* NVGMetal frontal: buffers, libraries, functions and compute pipelines (NVGMetal.h). */
#include <os/lock.h>
#include <sys/stat.h>
#include <stdio.h>
#import "NVGMetal.h"
#import "NVGMTLInternal.h"   /* NVGMTLPassDumpNow */
#import "NVGMTLArguments.h"
#import "NVGMTLMetal4.h"
#import "NVGMTLTextures.h"
#import <objc/message.h>
#import <objc/runtime.h>
#include <string.h>
#include "air2nvvm_api.h"
#include <CommonCrypto/CommonDigest.h>
#include <pthread.h>
#include "nvg_binding_abi.h"
#include "nvg_s3_pipeline.h"
#include "nvg_shader.h"
#include "nvg_live.h"
#include <unistd.h>

/* ==== buffers ====================================================================================================== */
/* Pipelines and the device's recovery (PA3, 19-dic). The translation (air2nvvm, one LLVM context per call) needs no
 * lock of ours; the S3 context holds its key cache and device under its own mutex, and NVIDIA's compiler takes its own.
 * In the apps pipelines are made on several threads at once and hold this lock shared (NVG_COMPILE_PARALLEL=0: one at a
 * time, as before; WindowServer only with =1). The recovery always takes it alone, so no
 * pipeline is being made while the S3 context moves to the new device. */
static pthread_rwlock_t compile_rw = PTHREAD_RWLOCK_INITIALIZER;
static int compile_parallel(void);
int NVGMTLCompileParallel(void) { return compile_parallel(); }
static int compile_parallel(void)
{
    static _Atomic int on = -1;
    int v = on;
    if (v < 0) {
        /* on by default in the apps since final47 (tanda 54/1/3 with it, the one FAIL the M27 probe's own 2x assumption);
         * WindowServer takes it with =1 until a K1 shows the compositor under it, as with NVG_MESH. =0 / =1 force it. */
        const char *e = getenv("NVG_COMPILE_PARALLEL");
        if (e && (e[0] == '0' || e[0] == '1')) v = e[0] == '1';
        else v = strcmp(getprogname(), "WindowServer") != 0;
        on = v;
    }
    return v;
}
void NVGMTLCompileLock(void) { if (compile_parallel()) pthread_rwlock_rdlock(&compile_rw); else pthread_rwlock_wrlock(&compile_rw); }
void NVGMTLCompileUnlock(void) { pthread_rwlock_unlock(&compile_rw); }
void NVGMTLCompileExclusive(void) { pthread_rwlock_wrlock(&compile_rw); }

@implementation NVGMTLBuffer {
    NVGMTLDevice *_device;
    struct nvg_buffer *_b;
    MTLResourceOptions _options;
    NSString *_label;
    uint64_t _touched;
}
@synthesize label = _label;
@synthesize nvgTouched = _touched;
- (instancetype)initWithDevice:(NVGMTLDevice *)device buffer:(struct nvg_buffer *)b options:(MTLResourceOptions)options
{
    if (!(self = [super init])) { nvg_buffer_destroy(device.core, b); return nil; }
    _device = device; _b = b; _options = options;
    return self;
}
/* SkyLight's private stand-in constructor (K1-30). Reuse the real host-page
 * import, including its alignment, lifetime and deallocator checks; never make
 * an apparently valid buffer without backing memory. The private caller's
 * contract still needs a physical validation. */
- (instancetype)initStandinWithDevice:(id<MTLDevice>)device bytesNoCopy:(void *)bytes
                               length:(NSUInteger)length deallocator:(void (^)(void *, NSUInteger))deallocator
{
    if (!(self = [super init])) return nil;
    if (![device isKindOfClass:[NVGMTLDevice class]]) {
        NVGMTLLog("initStandinWithDevice: refused foreign device %s", device ? object_getClassName(device) : "nil");
        return nil;
    }
    static _Atomic unsigned long nstandin;   /* SkyLight calls this every frame: log the first few, then every 4096th */
    unsigned long n = ++nstandin;
    if (n <= 4 || (n & 4095) == 0)
        NVGMTLLog("initStandinWithDevice: importing %lu bytes through Shared no-copy (call %lu)", (unsigned long)length, n);
    return (id)[device newBufferWithBytesNoCopy:bytes length:length options:MTLResourceStorageModeShared deallocator:deallocator];
}
- (void)dealloc { if (_b) nvg_buffer_destroy(_device.core, _b); }   /* released once the GPU is done with it */
- (struct nvg_buffer *)core { return _b; }
- (id<MTLDevice>)device { return _device; }
- (NSUInteger)length { return (NSUInteger)_b->length; }
- (void *)contents { const uint64_t t = NVGMTLPassDumpNow(); if (t) _touched = t; return _b->contents; }
- (uint64_t)gpuAddress
{
    if (NVGMTLMetal4Enabled()) { nvg_buffer_name_address(_b); NVGMTL4NoteBuffer(self, _b->address, _b->length); }
    return _b->address;
}
- (MTLResourceID)gpuResourceID { MTLResourceID r; r._impl = _b->rid; return r; }
- (MTLResourceOptions)resourceOptions { return _options; }
- (MTLStorageMode)storageMode { return (MTLStorageMode)((_options & MTLResourceStorageModeMask) >> MTLResourceStorageModeShift); }
- (MTLCPUCacheMode)cpuCacheMode { return (MTLCPUCacheMode)(_options & MTLResourceCPUCacheModeMask); }
- (MTLHazardTrackingMode)hazardTrackingMode { return MTLHazardTrackingModeTracked; }   /* every resource is tracked */
- (NSUInteger)allocatedSize { return (NSUInteger)_b->al.size; }
- (id<MTLHeap>)heap { return nil; }
- (NSUInteger)heapOffset { return 0; }
- (BOOL)isAliasable { return NO; }
- (void)makeAliasable {}
- (MTLPurgeableState)setPurgeableState:(MTLPurgeableState)state { (void)state; return MTLPurgeableStateNonVolatile; }
/* Managed is placed in coherent memory (nvg_buffer_create): the CPU's writes are visible without a copy */
- (void)didModifyRange:(NSRange)range { (void)range; const uint64_t t = NVGMTLPassDumpNow(); if (t) _touched = t; }
- (void)addDebugMarker:(NSString *)marker range:(NSRange)range { (void)marker; (void)range; }
- (void)removeAllDebugMarkers {}
/* newTextureWithDescriptor:offset:bytesPerRow: is the textures package's (NVGMTLTextures.m) */
- (id<MTLBuffer>)newRemoteBufferViewForDevice:(id<MTLDevice>)device { (void)device; return nil; }
- (id<MTLBuffer>)remoteStorageBuffer { return nil; }
@end

/* ==== functions ===================================================================================================== */
/* Apple's reflection: selectors of MTLFunction / MTLLibrary that only describe the code (no GPU object comes back), which
 * NVGMetal does not compute itself, are answered by Apple's own object for the same container. Before, the zero stub
 * returned nil, and CoreImage's +[CIColorKernel kernelWithString:] crashed in CIKernelReflection::consolidate on the
 * empty argument list (Preview, ImageKit's _clampImageAlphaTo01, K1 2026-12-14). */
@interface NVGMTLFunction ()
- (void)setLibrary:(NVGMTLLibrary *)library;
- (void)setLibraryAir;   /* its AIR is its library's own for its name: reflection shared through the library (C-028) */
@end
static BOOL apple_reflection(SEL s, BOOL library)
{
    static const char *const fn[] = { "functionInputs", "functionConstants" };   /* arguments / returnType: our own (below) */
    static const char *const lib[] = { "externFunctionNames" };
    const char *n = sel_getName(s);
    const char *const *t = library ? lib : fn;
    size_t k = library ? sizeof lib / sizeof *lib : sizeof fn / sizeof *fn;
    for (size_t i = 0; i < k; i++) if (!strcmp(n, t[i])) return YES;
    return NO;
}

/* ---- visible / stitchable function reflection ----------------------------------------------------------------------
 * MTLFunction's private -returnType and -arguments for a [[visible]] / [[stitchable]] function, built from its AIR's
 * !air.visible entry (air2nvvm_visible_reflection). CoreImage reads them for every CIKL kernel (CIKernelReflection::
 * reflect, then consolidate with what it parsed from the CIKL): with no arguments it wrote through a NULL vector
 * (Preview crashed opening any image, K1 14-dic). Apple's own function object from a library NVGMetal's device made has
 * no reflection either (it is compiled without a backend), so these are ours. The binding type values are the ones
 * Apple's objects give for these arguments: 18 a value, 29 a struct (CoreImage's coreimage::Destination). */
static MTLDataType nvg_dtype(NSString *t)
{
    static const struct { const char *base; MTLDataType first; } tb[] = {
        { "float", MTLDataTypeFloat }, { "half", MTLDataTypeHalf }, { "int", MTLDataTypeInt }, { "uint", MTLDataTypeUInt },
        { "short", MTLDataTypeShort }, { "ushort", MTLDataTypeUShort }, { "char", MTLDataTypeChar }, { "uchar", MTLDataTypeUChar },
        { "bool", MTLDataTypeBool }, { "long", MTLDataTypeLong }, { "ulong", MTLDataTypeULong } };
    const char *c = t.UTF8String;
    for (size_t i = 0; c && i < sizeof tb / sizeof *tb; i++) {
        size_t n = strlen(tb[i].base);
        if (strncmp(c, tb[i].base, n)) continue;
        if (!c[n]) return tb[i].first;
        if (c[n] >= '2' && c[n] <= '4' && !c[n + 1]) return (MTLDataType)(tb[i].first + (NSUInteger)(c[n] - '1'));
    }
    return MTLDataTypeNone;
}
@interface NVGMTLVisType : NSObject
@property (nonatomic) MTLDataType dataType;
@property (nonatomic, copy) NSString *typeName;      /* structs */
@property (nonatomic, copy) NSArray *members;        /* structs: NVGMTLVisMember */
@end
@interface NVGMTLVisMember : NSObject
@property (nonatomic, copy) NSString *name;
@property (nonatomic) NSUInteger offset, argumentIndex;
@property (nonatomic) MTLDataType dataType;
@end
@implementation NVGMTLVisMember
- (id)arrayType { return nil; }
- (id)structType { return nil; }
- (id)pointerType { return nil; }
- (id)textureReferenceType { return nil; }
@end
@implementation NVGMTLVisType
- (id)memberByName:(NSString *)n { for (NVGMTLVisMember *m in self.members) if ([m.name isEqualToString:n]) return m; return nil; }
- (id)elementStructType { return nil; }
@end
@interface NVGMTLVisArgument : NSObject
@property (nonatomic, copy) NSString *name;
@property (nonatomic) NSUInteger type, index;
@property (nonatomic, strong) NVGMTLVisType *dataTypeDescription;
@end
@implementation NVGMTLVisArgument
- (MTLDataType)dataType { return self.dataTypeDescription.dataType; }
- (MTLBindingAccess)access { return MTLBindingAccessReadOnly; }
- (BOOL)isUsed { return NO; }
- (BOOL)isActive { return NO; }
- (BOOL)isArgument { return NO; }
- (NSUInteger)arrayLength { return 1; }
- (NSString *)description { return [NSString stringWithFormat:@"<visible argument %@ type %lu dataType %lu>", self.name, (unsigned long)self.type, (unsigned long)self.dataType]; }
@end
static NSDictionary *nvg_visible_reflection(NSData *air, NSString *name)
{
    char *j = air2nvvm_visible_reflection(air.bytes, air.length, name.UTF8String);
    if (!j) return nil;
    NSDictionary *d = [NSJSONSerialization JSONObjectWithData:[NSData dataWithBytesNoCopy:j length:strlen(j) freeWhenDone:YES] options:0 error:NULL];
    if (![d isKindOfClass:[NSDictionary class]]) return nil;
    NVGMTLVisType *ret = [NVGMTLVisType new];
    ret.dataType = nvg_dtype(d[@"ret"]);
    NSMutableArray *args = [NSMutableArray array];
    for (NSDictionary *a in d[@"args"]) {
        NVGMTLVisArgument *b = [NVGMTLVisArgument new];
        b.name = a[@"name"]; b.index = args.count;
        NVGMTLVisType *t = [NVGMTLVisType new];
        if ([a[@"struct"] intValue]) {
            b.type = 29; t.dataType = MTLDataTypeStruct; t.typeName = a[@"type_name"];
            NSMutableArray *ms = [NSMutableArray array];
            for (NSDictionary *f in a[@"fields"]) {
                NVGMTLVisMember *m = [NVGMTLVisMember new];
                m.name = f[@"name"]; m.offset = [f[@"offset"] unsignedIntegerValue]; m.dataType = nvg_dtype(f[@"type"]);
                m.argumentIndex = ms.count; [ms addObject:m];
            }
            t.members = ms;
        } else { b.type = 18; t.dataType = nvg_dtype(a[@"type"]); }
        b.dataTypeDescription = t;
        [args addObject:b];
    }
    NVGMTLLog("visible function %s: returns %lu, %lu argument(s)", name.UTF8String, (unsigned long)ret.dataType, (unsigned long)args.count);
    return @{ @"ret": ret, @"args": args };
}

/* ---- vertexAttributes / stageInputAttributes (SEL-001) -------------------------------------------------------------
 * Engines build their MTLVertexDescriptor from these (index, type, active). From the AIR's input metadata
 * (air2nvvm_vertex_attributes): [[stage_in]] fields, per-patch inputs and patch_control_point<T> fields. */
@interface NVGMTLVertexAttr : MTLVertexAttribute
@property (nonatomic, copy) NSString *nvgName;
@property (nonatomic) NSUInteger nvgIndex;
@property (nonatomic) MTLDataType nvgType;
@property (nonatomic) BOOL nvgActive, nvgPatch, nvgCP;
@end
@implementation NVGMTLVertexAttr
- (NSString *)name { return self.nvgName; }
- (NSUInteger)attributeIndex { return self.nvgIndex; }
- (MTLDataType)attributeType { return self.nvgType; }
- (BOOL)isActive { return self.nvgActive; }
- (BOOL)isPatchData { return self.nvgPatch; }
- (BOOL)isPatchControlPointData { return self.nvgCP; }
@end
@interface NVGMTLStageAttr : MTLAttribute
@property (nonatomic, copy) NSString *nvgName;
@property (nonatomic) NSUInteger nvgIndex;
@property (nonatomic) MTLDataType nvgType;
@property (nonatomic) BOOL nvgActive, nvgPatch, nvgCP;
@end
@implementation NVGMTLStageAttr
- (NSString *)name { return self.nvgName; }
- (NSUInteger)attributeIndex { return self.nvgIndex; }
- (MTLDataType)attributeType { return self.nvgType; }
- (BOOL)isActive { return self.nvgActive; }
- (BOOL)isPatchData { return self.nvgPatch; }
- (BOOL)isPatchControlPointData { return self.nvgCP; }
@end
/* the function's attributes as objects of class c (NVGMTLVertexAttr or NVGMTLStageAttr); nil when the AIR has none */
static NSArray *nvg_attributes(NSData *air, NSString *name, Class c)
{
    char *j = air2nvvm_vertex_attributes(air.bytes, air.length, name.UTF8String);
    if (!j) return nil;
    NSArray *a = [NSJSONSerialization JSONObjectWithData:[NSData dataWithBytesNoCopy:j length:strlen(j) freeWhenDone:YES] options:0 error:NULL];
    if (![a isKindOfClass:[NSArray class]]) return nil;
    NSMutableArray *out = [NSMutableArray arrayWithCapacity:a.count];
    for (NSDictionary *e in a) {
        NVGMTLVertexAttr *v = [c new];   /* both classes have the same properties */
        v.nvgName = e[@"name"]; v.nvgIndex = [e[@"index"] unsignedIntegerValue]; v.nvgType = nvg_dtype(e[@"type"]);
        v.nvgActive = [e[@"active"] boolValue]; v.nvgPatch = [e[@"patch"] boolValue]; v.nvgCP = [e[@"cp"] boolValue];
        [out addObject:v];
    }
    return out;
}

/* NVG_SHADER_DUMP=<dir>: every Metal library the process makes goes once to <dir>/lib-<fnv64>.metallib (its Metal
 * source beside it as .metal when it came from source), and every function made with constants adds a line to
 * <dir>/functions-<pid>.txt (FNV-64 of its AIR, name, air2nvvm --fc). Off by default; for offline analysis of an app's
 * shaders on the machine that ran it (its shaders are the app's property and stay there). */
static const char *shader_dump_dir(void)
{
    static const char *d; static dispatch_once_t once;
    dispatch_once(&once, ^{
        const char *e = getenv("NVG_SHADER_DUMP");
        if (e && *e) { d = strdup(e); mkdir(d, 0700); }
    });
    return d;
}
static uint64_t shader_fnv(NSData *b)
{
    uint64_t h = 1469598103934665603ull;
    const uint8_t *p = b.bytes;
    for (NSUInteger i = 0; i < b.length; i++) h = (h ^ p[i]) * 1099511628211ull;
    return h;
}
void NVGMTLShaderDumpLibrary(NSData *container, NSString *source);
void NVGMTLShaderDumpLibrary(NSData *container, NSString *source)
{
    const char *d = shader_dump_dir();
    if (!d || !container.length) return;
    char path[900];
    const unsigned long long h = shader_fnv(container);
    snprintf(path, sizeof path, "%s/lib-%016llx.metallib", d, h);
    if (access(path, F_OK)) [container writeToFile:@(path) atomically:YES];
    if (source.length) {
        snprintf(path, sizeof path, "%s/lib-%016llx.metal", d, h);
        if (access(path, F_OK)) [source writeToFile:@(path) atomically:YES encoding:NSUTF8StringEncoding error:NULL];
    }
}
static void shader_dump_function(NSString *name, NSData *air, NSString *fc)
{
    const char *d = shader_dump_dir();
    if (!d || !fc.length) return;
    static os_unfair_lock lk = OS_UNFAIR_LOCK_INIT;
    char path[900];
    snprintf(path, sizeof path, "%s/functions-%d.txt", d, (int)getpid());
    os_unfair_lock_lock(&lk);
    FILE *o = fopen(path, "a");
    if (o) { fprintf(o, "%016llx %s %s\n", (unsigned long long)shader_fnv(air), name.UTF8String ?: "?", fc.UTF8String); fclose(o); }
    os_unfair_lock_unlock(&lk);
}

@implementation NVGMTLFunction {
    NSDictionary *_visRefl;   /* nvg_visible_reflection, or NSNull */
    NSArray *_attrs;          /* nvg_attributes, or NSNull */
    uint8_t _bitCodeHash[CC_SHA256_DIGEST_LENGTH];
    BOOL _hashed;
    NVGMTLLibrary *_library;   /* Apple's reflection (apple_reflection) */
    id _apple, _appleFc;
    NVGMTLDevice *_device;
    NSString *_name, *_label, *_fc;
    MTLFunctionType _type;
    NSData *_air;
    BOOL _libraryAir;
}
@synthesize label = _label;
@synthesize fcValues = _fcValues;
@synthesize specializedName = _specializedName;
- (instancetype)initWithDevice:(NVGMTLDevice *)device name:(NSString *)name type:(MTLFunctionType)type air:(NSData *)air
                            fc:(NSString *)fc
{
    if (!(self = [super init])) return nil;
    _device = device; _name = name; _type = type; _air = air; _fc = fc;
    shader_dump_function(name, air, fc);   /* NVG_SHADER_DUMP */
    return self;
}
- (void)setLibrary:(NVGMTLLibrary *)library { _library = library; }
- (void)setLibraryAir { _libraryAir = YES; }
/* MTLFunctionSPI (CoreImage, PB6): the dynamic libraries a function links. NVGMetal does not link any into a function
 * (supportsFunctionPointers is NO), so none, as the reference answers. */
- (NSArray *)importedLibraries { return nil; }
- (NVGMTLLibrary *)nvgLibrary { return _library; }
- (NVGMTLFunction *)copyWithAir:(NSData *)air
{
    NVGMTLFunction *c = [[NVGMTLFunction alloc] initWithDevice:_device name:_name type:_type air:air fc:_fc];
    [c setLibrary:_library]; c.fcValues = _fcValues; c.label = _label; c.specializedName = _specializedName;
    return c;
}
- (id)forwardingTargetForSelector:(SEL)s
{
    if (!apple_reflection(s, NO) || !_library) return nil;
    @synchronized (self) {
        if (!_apple) {
            id lib = _library.appleLibrary;
            _apple = [lib respondsToSelector:@selector(newFunctionWithName:)] ? [lib newFunctionWithName:_name] : nil;
            if (!_apple) NVGMTLLog("function %s: Apple's library has no reflection of it", _name.UTF8String);
        }
    }
    return [_apple respondsToSelector:s] ? _apple : nil;
}
/* Apple's function object for this one (its library's twin), for Apple's own stitcher and linker (stitched libraries,
 * NVGMTLPipelineCache.m). nil when Apple cannot make it, or when this function carries constant values (fc): the twin
 * would be the unspecialised function. */
- (id)appleTwin
{
    if (!_library) return nil;
    @synchronized (self) {
        if (_specializedName.length) {
            /* MPS's MPSKernelDAG names each specialisation (MTLFunctionDescriptor.specializedName, read_0_268435472__f and
             * read_1_268435472__f of one read_f) in its DAG: the twin is Apple's function made from the same descriptor,
             * else two twins named read_f made Apple's stitcher refuse "duplicated symbol 'read_f'" (PB7, MPSGraph) */
            if (!_appleFc) {
                id lib = _library.appleLibrary;
                MTLFunctionDescriptor *fd = [MTLFunctionDescriptor functionDescriptor];
                fd.name = _name; fd.specializedName = _specializedName; fd.constantValues = _fcValues;
                NSError *e = nil;
                _appleFc = [lib respondsToSelector:@selector(newFunctionWithDescriptor:error:)] ? [lib newFunctionWithDescriptor:fd error:&e] : nil;
                if (!_appleFc) NVGMTLLog("function %s (%s): no Apple twin: %s", _name.UTF8String, _specializedName.UTF8String,
                                         e ? e.localizedDescription.UTF8String : (lib ? "Apple's library cannot make it" : "no Apple library"));
            }
            return _appleFc;
        }
        if (_fc.length) {
            /* constant values (CoreImage's _ci_early_out...): the twin is Apple's function specialised with the same values */
            if (!_appleFc && _fcValues) {
                id lib = _library.appleLibrary;
                NSError *e = nil;
                _appleFc = [lib respondsToSelector:@selector(newFunctionWithName:constantValues:error:)]
                               ? [lib newFunctionWithName:_name constantValues:_fcValues error:&e] : nil;
                if (!_appleFc) NVGMTLLog("function %s: no Apple twin with its constant values: %s", _name.UTF8String,
                                         e ? e.localizedDescription.UTF8String : (lib ? "Apple's library cannot specialise" : "no Apple library"));
            }
            return _appleFc;
        }
        if (!_apple) {
            id lib = _library.appleLibrary;
            _apple = [lib respondsToSelector:@selector(newFunctionWithName:)] ? [lib newFunctionWithName:_name] : nil;
            if (!_apple) NVGMTLLog("function %s: no Apple twin (%s)", _name.UTF8String, lib ? "Apple's library has no such function" : "no Apple library");
        }
        return _apple;
    }
}
- (NSDictionary *)visibleReflection
{
    @synchronized (self) {
        if (!_visRefl) {
            NSData *air = _air;
            NSString *name = _name;
            id (^make)(void) = ^id { return nvg_visible_reflection(air, name); };
            _visRefl = (_libraryAir && _library) ? [_library nvgReflection:[@"visible:" stringByAppendingString:_name] make:make]
                                                 : (make() ?: (id)[NSNull null]);
        }
        return _visRefl == (id)[NSNull null] ? nil : _visRefl;
    }
}
/* MTLFunction's private -bitCodeHash: a pointer to the 32-byte SHA-256 of the function's bitcode, which CoreImage
 * (CI::MetalKernel::MetalKernel) copies as its kernel cache key without a nil check (the zero stub crashed Preview
 * right after the reflection, K1 14-dic). The AIR this function compiles, with its constant values, decides it. */
- (const uint8_t *)bitCodeHash
{
    @synchronized (self) {
        if (!_hashed) {
            CC_SHA256_CTX c;
            CC_SHA256_Init(&c);
            CC_SHA256_Update(&c, _air.bytes, (CC_LONG)_air.length);
            if (_fc.length) { const char *f = _fc.UTF8String; CC_SHA256_Update(&c, f, (CC_LONG)strlen(f)); }
            CC_SHA256_Final(_bitCodeHash, &c);
            _hashed = YES;
        }
        return _bitCodeHash;
    }
}
- (NSArray *)arguments { return self.visibleReflection[@"args"] ?: @[]; }
- (id)returnType { return self.visibleReflection[@"ret"]; }
- (id<MTLDevice>)device { return _device; }
- (NSString *)name { return _name; }
- (MTLFunctionType)functionType { return _type; }
- (NSData *)air { return _air; }
- (NSString *)fcArgument { return _fc; }
- (MTLFunctionOptions)options { return MTLFunctionOptionNone; }
- (MTLPatchType)patchType { return MTLPatchTypeNone; }
- (NSInteger)patchControlPointCount { return -1; }
- (NSArray *)nvgAttributes:(MTLFunctionType)want class:(Class)c
{
    if (_type != want) return nil;
    @synchronized (self) {
        if (!_attrs) {
            NSData *air = _air;
            NSString *name = _name;
            id (^make)(void) = ^id { return nvg_attributes(air, name, c); };
            _attrs = (_libraryAir && _library) ? [_library nvgReflection:[@"attributes:" stringByAppendingString:_name] make:make]
                                               : (make() ?: (id)[NSNull null]);
        }
        return _attrs == (id)[NSNull null] ? nil : _attrs;
    }
}
- (NSArray<MTLVertexAttribute *> *)vertexAttributes { return [self nvgAttributes:MTLFunctionTypeVertex class:[NVGMTLVertexAttr class]]; }
- (NSArray<MTLAttribute *> *)stageInputAttributes { return [self nvgAttributes:MTLFunctionTypeKernel class:[NVGMTLStageAttr class]]; }
- (NSDictionary<NSString *, MTLFunctionConstant *> *)functionConstantsDictionary { return @{}; }
- (id<MTLArgumentEncoder>)newArgumentEncoderWithBufferIndex:(NSUInteger)i { return NVGMTLArgsFunctionEncoder(self, i); }
/* MTLFunction still declares this method with the deprecated MTLArgument type */
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
- (id<MTLArgumentEncoder>)newArgumentEncoderWithBufferIndex:(NSUInteger)i reflection:(MTLAutoreleasedArgument *)r
{
    /* The buffer's MTLArgument, as Apple's driver gives it: No Man's Sky hashes its name and bufferStructType's member
     * names (djb2) into the key of gUniqueShaderArguments. With nil every function's key was its buffer's name alone, so
     * functions with different handle lists shared one entry and SetTexture indexed another function's handles: a
     * message to a non-object in AllocShaderBufferMemory (objc_msgSend setArgumentBuffer:offset:, 15-17 dic). */
    if (r) {
        *r = nil;
        for (MTLArgument *a in NVGMTLArgsArguments(self, NULL))
            if (a.type == MTLArgumentTypeBuffer && a.index == i) { *r = a; break; }
    }
    return [self newArgumentEncoderWithBufferIndex:i];
}
#pragma clang diagnostic pop
@end

/* ==== libraries ===================================================================================================== */
@class NVGMTLLibrary;
static void NVGMTLPretranslate(NVGMTLLibrary *lib, NVGMTLDevice *device);
@implementation NVGMTLLibrary {
    NVGMTLDevice *_device;
    NSData *_data;                  /* owns the bytes every function's AIR points into */
    struct nvg_mtlb _m;
    NSString *_label;
    NSArray<NSString *> *_names;
    id _appleLibrary;
    NSMutableDictionary *_refl;     /* nvgReflection:make: */
}
@synthesize label = _label;
@synthesize data = _data;
- (void)setAppleLibrary:(id)a { @synchronized (self) { _appleLibrary = a; } }
/* made outside the lock (a bitcode parse can take a while); the first one stored is the one every caller gets */
- (id)nvgReflection:(NSString *)key make:(id (^)(void))make
{
    @synchronized (self) {
        id v = _refl[key];
        if (v) return v;
    }
    id v = make() ?: (id)[NSNull null];
    @synchronized (self) {
        if (!_refl) _refl = [NSMutableDictionary dictionary];
        id had = _refl[key];
        if (had) return had;
        _refl[key] = v;
        return v;
    }
}
- (id)appleLibrary
{
    @synchronized (self) {
        if (!_appleLibrary) _appleLibrary = [_device appleLibraryWithData:_data] ?: [NSNull null];
        return _appleLibrary == [NSNull null] ? nil : _appleLibrary;
    }
}
- (id)forwardingTargetForSelector:(SEL)s
{
    if (!apple_reflection(s, YES)) return nil;
    id a = self.appleLibrary;
    return [a respondsToSelector:s] ? a : nil;
}
- (instancetype)initWithDevice:(NVGMTLDevice *)device data:(NSData *)data error:(NSError **)error
{ if (error) *error = nil;
    if (!(self = [super init])) return nil;
    _device = device; _data = data;
    const char *why = NULL;
    if (nvg_mtlb_parse(data.bytes, data.length, &_m, &why)) {
        if (error) *error = NVGMTLError(MTLLibraryErrorUnsupported, @"not a Metal library NVGMetal can read: %s", why);
        NVGMTLLog("library of %lu bytes refused: %s", (unsigned long)data.length, why ? why : "unreadable");
        return nil;
    }
    NSMutableArray *n = [NSMutableArray arrayWithCapacity:_m.count];
    for (uint32_t i = 0; i < _m.count; i++) {
        if (nvg_mtlb_function_type(_m.fn[i].kind)) [n addObject:[NSString stringWithUTF8String:_m.fn[i].name]];
    }
    _names = n;
    NVGMTLShaderDumpLibrary(data, nil);   /* NVG_SHADER_DUMP */
    NVGMTLPretranslate(self, device);
    return self;
}
- (void)dealloc { nvg_mtlb_free(&_m); }
/* M27 (AUDITORIA-REFERENCIA; the reference's nvmtl_pretranslate.h): the kernels of a new library are translated and
 * compiled once in the background, at utility QoS, before the app asks for their pipelines, so the first dispatch of a
 * cold cache does not stall the app's thread. Only what the pipeline's first variant would compile is made: the kernel as
 * it is in the library (no function constants, no stage-in, no threadgroup lengths), 32x1x1 threads (make()). The stage
 * lands in the pipeline cache; when the app asks for the same pipeline it waits for the compile lock and finds it there
 * (a kernel being compiled in the background is never compiled twice). The app's own compiles go first: after each kernel
 * the lock is left free for a moment. A kernel the translator or the compiler refuses is skipped in silence. A kernel
 * that reads function constants is not made at all: without their values it is not what the app will run, and some of
 * those variants take NVIDIA's compiler down with the app, which never asked for them (llama.cpp's ggml kernels, 1-ene:
 * SIGSEGV in libnvidia-gpucomp while its libraries were still loading). Off with
 * /Users/Shared/xnu-nvg/live/NVG_PRETRANSLATE=0. */
static void NVGMTLPretranslate(NVGMTLLibrary *lib, NVGMTLDevice *device)
{
    static struct nvg_live live;
    if (!device.computeLayoutMeasured || !device.shaderCompiler || nvg_live_off(&live, "NVG_PRETRANSLATE")) return;
    NSMutableArray<NSString *> *kernels = [NSMutableArray array];
    for (uint32_t i = 0; i < lib->_m.count && kernels.count < 256; i++)
        if (nvg_mtlb_function_type(lib->_m.fn[i].kind) == MTLFunctionTypeKernel)
            [kernels addObject:[NSString stringWithUTF8String:lib->_m.fn[i].name]];
    if (!kernels.count) return;
    static dispatch_queue_t q;
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        q = dispatch_queue_create("com.theformidable.nvgmetal.pretranslate",
                                  dispatch_queue_attr_make_with_qos_class(DISPATCH_QUEUE_SERIAL, QOS_CLASS_UTILITY, 0));
    });
    NSData *data = lib->_data;   /* the library's bytes stay while the queue holds them, the library may go */
    struct nvg_shader *shader = device.shaderCompiler;
    dispatch_async(q, ^{
        id keep = device;   /* the shader is the device's */
        const uint64_t t0 = clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
        struct nvg_mtlb m;
        const char *why = NULL;
        if (nvg_mtlb_parse(data.bytes, data.length, &m, &why)) return;
        unsigned done = 0, skipped = 0;
        for (NSString *name in kernels) {
            const struct nvg_mtlb_function *f = nvg_mtlb_find(&m, name.UTF8String);
            if (!f) continue;
            if (air2nvvm_function_constant_count(f->air, f->air_size) != 0) { skipped++; continue; }   /* or unreadable */
            struct nvg_shader_fn fn = { f->air, f->air_size, f->name, { 32, 1, 1 }, 0, NULL };
            struct nvg_shader_stage k;
            memset(&k, 0, sizeof k);
            NVGMTLCompileLock();
            const int r = nvg_shader_stage_nvuc(shader, &fn, AIR2NVVM_KERNEL, NULL, NULL, NULL, &k);
            NVGMTLCompileUnlock();
            nvg_shader_stage_free(&k);
            if (!r) done++;
            usleep(1000);
        }
        nvg_mtlb_free(&m);
        NVGMTLLog("pretranslate: %u of %lu kernels of a new library ready (%u with function constants left to the app) in %.0f ms",
                  done, (unsigned long)kernels.count, skipped, (double)(clock_gettime_nsec_np(CLOCK_UPTIME_RAW) - t0) / 1e6);
        (void)keep;
    });
}
- (id<MTLDevice>)device { return _device; }
- (NSArray<NSString *> *)functionNames { return _names; }
/* the container header's file type (byte 10): 2 is a dynamic library */
- (MTLLibraryType)type
{
    const uint8_t *h = _data.bytes;
    return _data.length > 10 && h[10] == 2 ? MTLLibraryTypeDynamic : MTLLibraryTypeExecutable;
}
- (NSString *)installName { return self.type == MTLLibraryTypeDynamic ? _nvgInstallName : nil; }
- (NSArray<NSData *> *)allFunctionAIR
{
    NSMutableArray *a = [NSMutableArray arrayWithCapacity:_m.count];
    for (uint32_t i = 0; i < _m.count; i++)
        [a addObject:[_data subdataWithRange:NSMakeRange((NSUInteger)(_m.fn[i].air - (const uint8_t *)_data.bytes), _m.fn[i].air_size)]];
    return a;
}
- (id<MTLFunction>)functionNamed:(NSString *)name fc:(NSString *)fc
{
    const struct nvg_mtlb_function *f = nvg_mtlb_find(&_m, name.UTF8String);
    uint32_t t = f ? nvg_mtlb_function_type(f->kind) : 0;
    NVGMTLNoteFunction(name, fc, t != 0);   /* P10: WindowServer's census, nothing in any other process */
    if (!t) {
        /* a library of another framework (MetalFX's) whose function this one cannot hand over: nothing else says why the
         * caller got nil (Apple's code then asserts on it), so the miss is named: absent, or of a kind not read here */
        if (f) NVGMTLLog("function %s of a library: kind 0x%x is not a vertex, fragment or kernel function this device reads", name.UTF8String, (unsigned)f->kind);
        else NVGMTLLog("function %s: not in the library (%u functions)", name.UTF8String, (unsigned)_m.count);
        return nil;
    }
    NSData *air = [_data subdataWithRange:NSMakeRange((NSUInteger)(f->air - (const uint8_t *)_data.bytes), f->air_size)];
    NVGMTLFunction *fn = [[NVGMTLFunction alloc] initWithDevice:_device name:name type:(MTLFunctionType)t air:air fc:fc];
    [fn setLibrary:self];
    [fn setLibraryAir];   /* constant values do not change what reflection reads from the AIR */
    return fn;
}
- (id<MTLFunction>)newFunctionWithName:(NSString *)name { return [self functionNamed:name fc:nil]; }

/* One scalar component as air2nvvm's --fc takes it (a decimal integer, or a float); nil for a type that is not scalar */
static NSString *fc_scalar(NSUInteger type, const void *data)
{
    switch (type) {
    case MTLDataTypeBool: return *(const uint8_t *)data ? @"1" : @"0";
    case MTLDataTypeChar: return [NSString stringWithFormat:@"%d", *(const int8_t *)data];
    case MTLDataTypeUChar: return [NSString stringWithFormat:@"%u", *(const uint8_t *)data];
    case MTLDataTypeShort: return [NSString stringWithFormat:@"%d", *(const int16_t *)data];
    case MTLDataTypeUShort: return [NSString stringWithFormat:@"%u", *(const uint16_t *)data];
    case MTLDataTypeInt: return [NSString stringWithFormat:@"%d", *(const int32_t *)data];
    case MTLDataTypeUInt: return [NSString stringWithFormat:@"%u", *(const uint32_t *)data];
    case MTLDataTypeLong: return [NSString stringWithFormat:@"%lld", *(const long long *)data];
    case MTLDataTypeULong: return [NSString stringWithFormat:@"%llu", *(const unsigned long long *)data];
    case MTLDataTypeFloat: return [NSString stringWithFormat:@"%.9g", (double)*(const float *)data];
    case MTLDataTypeHalf: return [NSString stringWithFormat:@"%.5g", (double)*(const _Float16 *)data];
    default: return nil;
    }
}

/* One constant value as air2nvvm's --fc takes it: a scalar, or a vector as x:y:z:w (air2nvvm builds the vector from the
 * components, 28th K1: QuartzCore's uchar4 fc_color_opcodes0). Components are packed in the value's bytes, as
 * setConstantValue:type: copied them. nil for any other type (structs, arrays, matrices, resources). */
static NSString *fc_value(NSUInteger type, const void *data)
{
    static const struct { MTLDataType vec, scalar; unsigned n, size; } vectors[] = {
        { MTLDataTypeBool2, MTLDataTypeBool, 2, 1 }, { MTLDataTypeBool3, MTLDataTypeBool, 3, 1 }, { MTLDataTypeBool4, MTLDataTypeBool, 4, 1 },
        { MTLDataTypeChar2, MTLDataTypeChar, 2, 1 }, { MTLDataTypeChar3, MTLDataTypeChar, 3, 1 }, { MTLDataTypeChar4, MTLDataTypeChar, 4, 1 },
        { MTLDataTypeUChar2, MTLDataTypeUChar, 2, 1 }, { MTLDataTypeUChar3, MTLDataTypeUChar, 3, 1 }, { MTLDataTypeUChar4, MTLDataTypeUChar, 4, 1 },
        { MTLDataTypeShort2, MTLDataTypeShort, 2, 2 }, { MTLDataTypeShort3, MTLDataTypeShort, 3, 2 }, { MTLDataTypeShort4, MTLDataTypeShort, 4, 2 },
        { MTLDataTypeUShort2, MTLDataTypeUShort, 2, 2 }, { MTLDataTypeUShort3, MTLDataTypeUShort, 3, 2 }, { MTLDataTypeUShort4, MTLDataTypeUShort, 4, 2 },
        { MTLDataTypeHalf2, MTLDataTypeHalf, 2, 2 }, { MTLDataTypeHalf3, MTLDataTypeHalf, 3, 2 }, { MTLDataTypeHalf4, MTLDataTypeHalf, 4, 2 },
        { MTLDataTypeInt2, MTLDataTypeInt, 2, 4 }, { MTLDataTypeInt3, MTLDataTypeInt, 3, 4 }, { MTLDataTypeInt4, MTLDataTypeInt, 4, 4 },
        { MTLDataTypeUInt2, MTLDataTypeUInt, 2, 4 }, { MTLDataTypeUInt3, MTLDataTypeUInt, 3, 4 }, { MTLDataTypeUInt4, MTLDataTypeUInt, 4, 4 },
        { MTLDataTypeFloat2, MTLDataTypeFloat, 2, 4 }, { MTLDataTypeFloat3, MTLDataTypeFloat, 3, 4 }, { MTLDataTypeFloat4, MTLDataTypeFloat, 4, 4 },
        { MTLDataTypeLong2, MTLDataTypeLong, 2, 8 }, { MTLDataTypeLong3, MTLDataTypeLong, 3, 8 }, { MTLDataTypeLong4, MTLDataTypeLong, 4, 8 },
        { MTLDataTypeULong2, MTLDataTypeULong, 2, 8 }, { MTLDataTypeULong3, MTLDataTypeULong, 3, 8 }, { MTLDataTypeULong4, MTLDataTypeULong, 4, 8 },
    };
    for (size_t i = 0; i < sizeof vectors / sizeof vectors[0]; i++) {
        if (vectors[i].vec != type) continue;
        NSMutableArray<NSString *> *c = [NSMutableArray arrayWithCapacity:vectors[i].n];
        for (unsigned k = 0; k < vectors[i].n; k++) {
            NSString *v = fc_scalar(vectors[i].scalar, (const uint8_t *)data + k * vectors[i].size);
            if (!v) return nil;
            [c addObject:v];
        }
        return [c componentsJoinedByString:@":"];
    }
    return fc_scalar(type, data);
}

/* MTLFunctionConstantValues has no public getter: its values are read through the arrays Metal itself builds
 * (newIndexedConstantArray, newNamedConstantArray) and the fields of their elements (_index or _name, _dataType,
 * _data), each checked before it is read. If Metal changes that shape, the call fails with the reason. */
static NSString *fc_argument(MTLFunctionConstantValues *values, NSString **why)
{
    NSMutableArray<NSString *> *parts = [NSMutableArray new];
    for (int named = 0; named < 2; named++) {
        SEL s = sel_registerName(named ? "newNamedConstantArray" : "newIndexedConstantArray");
        if (![values respondsToSelector:s]) { *why = [NSString stringWithFormat:@"Metal has no %s", sel_getName(s)]; return nil; }
        /* a new... method returns its array retained: ARC takes that reference over */
        NSArray *a = CFBridgingRelease(((const void *(*)(id, SEL))objc_msgSend)(values, s));
        for (id v in a) {
            Ivar ki = class_getInstanceVariable([v class], named ? "_name" : "_index");
            Ivar ti = class_getInstanceVariable([v class], "_dataType"), di = class_getInstanceVariable([v class], "_data");
            if (!ki || !ti || !di) { *why = [NSString stringWithFormat:@"%s has no %s/_dataType/_data", object_getClassName(v), named ? "_name" : "_index"]; return nil; }
            const uint8_t *base = (const uint8_t *)(__bridge const void *)v;
            NSUInteger type = *(const NSUInteger *)(base + ivar_getOffset(ti));
            const void *data = *(const void *const *)(base + ivar_getOffset(di));
            NSString *val = data ? fc_value(type, data) : nil;
            id key = named ? object_getIvar(v, ki) : [NSString stringWithFormat:@"%lu", (unsigned long)*(const NSUInteger *)(base + ivar_getOffset(ki))];
            if (![key isKindOfClass:[NSString class]]) { *why = @"a constant without a name or index"; return nil; }
            if (!val) { *why = [NSString stringWithFormat:@"constant %@: data type %lu is not one NVGMetal folds", key, (unsigned long)type]; return nil; }
            /* a name goes to air2nvvm as is: it maps it to an index through the function's air.function_constants
             * (and refuses a name the function does not have, or one index given two values) */
            if (named && [key rangeOfCharacterFromSet:[NSCharacterSet characterSetWithCharactersInString:@"=,"]].location != NSNotFound) {
                *why = [NSString stringWithFormat:@"constant name \"%@\" contains '=' or ','", key];
                return nil;
            }
            [parts addObject:[NSString stringWithFormat:@"%@=%@", key, val]];
        }
    }
    return [parts componentsJoinedByString:@","];
}

- (id<MTLFunction>)newFunctionWithName:(NSString *)name constantValues:(MTLFunctionConstantValues *)values error:(NSError **)error
{ if (error) *error = nil;
    NSString *why = nil, *fc = values ? fc_argument(values, &why) : @"";
    if (!fc) {
        if (error) *error = NVGMTLError(MTLLibraryErrorUnsupported, @"function constants of %@: %@", name, why);
        return nil;
    }
    id<MTLFunction> f = [self functionNamed:name fc:fc.length ? fc : nil];
    if (!f && error) *error = NVGMTLError(MTLLibraryErrorFunctionNotFound, @"no function %@ in the library", name);
    if (f && fc.length && [(id)f isKindOfClass:[NVGMTLFunction class]] && !((NVGMTLFunction *)f).fcValues)
        ((NVGMTLFunction *)f).fcValues = values;   /* for its Apple twin (stitched libraries) */
    return f;
}
- (void)newFunctionWithName:(NSString *)name constantValues:(MTLFunctionConstantValues *)values
          completionHandler:(void (^)(id<MTLFunction>, NSError *))handler
{
    NSError *e = nil;
    id<MTLFunction> f = [self newFunctionWithName:name constantValues:values error:&e];
    handler(f, e);
}
- (id<MTLFunction>)newFunctionWithDescriptor:(MTLFunctionDescriptor *)d error:(NSError **)error
{ if (error) *error = nil;
    /* MTLFunctionOptionCompileToBinary (M5): a binary function is the function itself, its AIR linked into each pipeline
     * that lists it in binaryFunctions (NVGMTLLinkFunction): nothing is compiled ahead */
    id<MTLFunction> f = d.constantValues ? [self newFunctionWithName:d.name constantValues:d.constantValues error:error]
                                         : [self newFunctionWithName:d.name];
    if (!f && !d.constantValues && error) *error = NVGMTLError(MTLLibraryErrorFunctionNotFound, @"no function %@ in the library", d.name);
    /* a specialised name (MPS's stitched DAGs) belongs to this function object alone: a copy, as the library may hand
     * the same object to every request of this name and these constants */
    if (f && d.specializedName.length && [(id)f isKindOfClass:[NVGMTLFunction class]]) {
        NVGMTLFunction *c = [(NVGMTLFunction *)f copyWithAir:((NVGMTLFunction *)f).air];
        c.fcValues = d.constantValues ?: ((NVGMTLFunction *)f).fcValues;
        c.specializedName = d.specializedName;
        return c;
    }
    return f;
}
@end

/* ==== compute pipelines ============================================================================================== */
/* what a kernel variant is built from (nvg_kernel_build_fn): the function's AIR through nvg_shader into S3 */
struct kernel_src {
    struct nvg_shader *shader;
    struct nvg_s3_ctx *s3;
    struct nvg_s3_id layout_id;
    const void *air; size_t air_len;
    char *entry;                    /* malloc'd: CoreImage's stitched kernel names pass 300 characters */
    char *fc;                       /* air2nvvm --fc (malloc'd, freed with the pipeline), or NULL */
    char tile[16];                  /* air2nvvm --tile "WxH": a tile function, or empty */
    char samples[8];                /* ... and its --samples */
    char *stage_in;                 /* air2nvvm --stage-in (the descriptor's stageInputDescriptor, malloc'd), or NULL */
    char error[512];
};

static VkResult build_variant(void *ctx, VkPipelineLayout layout, const uint32_t local[3], const uint32_t tg_len[NVG_TG_SLOTS],
                              VkPipeline *out)
{
    struct kernel_src *k = ctx;
    char tg[NVG_TG_SLOTS * 24] = "", *p = tg;
    for (unsigned i = 0; i < NVG_TG_SLOTS; i++)
        if (tg_len[i]) p += snprintf(p, (size_t)(tg + sizeof tg - p), "%s%u=%u", p == tg ? "" : ",", i, tg_len[i]);
    const char *argv[10];
    int argc = 0;
    if (k->tile[0]) { argv[argc++] = "--tile"; argv[argc++] = k->tile; argv[argc++] = "--samples"; argv[argc++] = k->samples; }
    if (tg[0]) { argv[argc++] = "--tg-len"; argv[argc++] = tg; }
    if (k->fc) { argv[argc++] = "--fc"; argv[argc++] = k->fc; }
    if (k->stage_in) { argv[argc++] = "--stage-in"; argv[argc++] = k->stage_in; }
    struct nvg_shader_fn fn = { k->air, k->air_len, k->entry, { local[0], local[1], local[2] }, argc, argv };
    VkComputePipelineCreateInfo ci = { VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO, NULL, 0,
                                       { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, NULL, 0, VK_SHADER_STAGE_COMPUTE_BIT,
                                         VK_NULL_HANDLE, k->entry, NULL },
                                       layout, VK_NULL_HANDLE, 0 };
    char *err = NULL;
    /* one compile at a time per process: the compiler and the S3 key cache are shared by every pipeline */
    NVGMTLCompileLock();
    VkResult r = nvg_shader_compute_pipeline(k->shader, k->s3, &ci, &k->layout_id, &fn, out, &err);
    NVGMTLCompileUnlock();
    if (r) {
        snprintf(k->error, sizeof k->error, "%s (%ux%ux%u): %s", k->entry, local[0], local[1], local[2], err ? err : "no reason");
        NVGMTLLog("kernel %s", k->error);
    }
    free(err);
    return r;
}

/* A kernel of NVGMetal's own (metal/shader/builtin), AIR through the same path as an app's: the core dispatches it
 * (nvg_vis_sum: a Private visibility buffer's accumulated offsets). Compiled at its first dispatch. */
struct nvg_kernel *NVGMTLBuiltinKernelCreate(NVGMTLDevice *device, const void *air, size_t air_len, const char *entry, void **ctx)
{
    struct kernel_src *k = calloc(1, sizeof *k);
    if (!k) return NULL;
    k->shader = device.shaderCompiler; k->s3 = device.s3;
    k->air = air; k->air_len = air_len;
    if (!(k->entry = strdup(entry))) { free(k); return NULL; }
    const VkDescriptorSetLayoutCreateInfo *sets[NVG_PIPELINE_SETS]; const VkPushConstantRange *push;
    nvg_device_compute_layout(device.core, sets, &push);
    nvg_s3_layout_id(NVG_PIPELINE_SETS, sets, 1, push, &k->layout_id);
    struct nvg_kernel *kn = nvg_kernel_create(device.core, build_variant, k, 0);
    if (!kn) { free(k->entry); free(k); return NULL; }
    *ctx = k;
    return kn;
}
void NVGMTLBuiltinKernelDestroy(NVGMTLDevice *device, struct nvg_kernel *k, void *ctx)
{
    if (k) nvg_kernel_destroy(device.core, k);
    if (ctx) free(((struct kernel_src *)ctx)->entry);
    free(ctx);
}

@implementation NVGMTLComputePipelineState {
    NVGMTLDevice *_device;
    NVGMTLFunction *_function;     /* keeps the AIR alive */
    struct kernel_src _src;
    struct nvg_kernel *_kernel;
    NSString *_label;
    NSUInteger _max, _staticTG;
}
- (void)dealloc { if (_kernel) nvg_kernel_destroy(_device.core, _kernel); free(_src.entry); free(_src.fc); free(_src.stage_in); }
- (struct nvg_kernel *)kernel { return _kernel; }
- (id<MTLDevice>)device { return _device; }
- (NSString *)label { return _label; }
- (NSString *)nvgTraceName { return [NSString stringWithFormat:@"%@ %@", _label ?: @"", _function.name ?: @"-"]; }
- (NSUInteger)maxTotalThreadsPerThreadgroup { return _max; }
- (NSUInteger)threadExecutionWidth { return 32; }   /* a warp */
- (NSUInteger)staticThreadgroupMemoryLength { return _staticTG; }   /* the kernel's own threadgroup globals */
@synthesize supportIndirectCommandBuffers = _icb;
- (MTLResourceID)gpuResourceID { MTLResourceID r; r._impl = (uint64_t)(uintptr_t)_kernel; return r; }
- (NSUInteger)imageblockMemoryLengthForDimensions:(MTLSize)d { (void)d; return 0; }
- (MTLShaderValidation)shaderValidation { return MTLShaderValidationDefault; }

static NVGMTLComputePipelineState *make(NVGMTLDevice *device, NVGMTLFunction *function, NSString *label, NSUInteger max_threads,
                                        NSString *stage_in, NSString *tile, uint32_t samples,
                                        NSError **error)
{
    if (!device.core) {   /* the lazy device could not be opened (the card full): refuse, do not crash */
        if (error) *error = NVGMTLError(6, @"no GPU device for %@ (see the NVGMetal lines of the log)", function.name);
        return nil;
    }
    if (function.functionType != MTLFunctionTypeKernel) {
        if (error) *error = NVGMTLError(5, @"%@ is not a kernel", function.name);
        return nil;
    }
    /* without the measured words of the compute layout a kernel would compile without reaching any buffer: refused */
    if (!device.computeLayoutMeasured) {
        if (error) *error = NVGMTLError(MTLLibraryErrorCompileFailure, @"compute pipeline %@: the bundle has no measured compute layout "
                                        "(Resources/compute-layout/rules.txt and layout.txt)", function.name);
        return nil;
    }
    NVGMTLComputePipelineState *p = [NVGMTLComputePipelineState new];
    p->_device = device; p->_function = function; p->_label = label;
    /* its constexpr samplers (package "texturas"): one that Vulkan cannot express refuses the pipeline */
    if (!NVGMTLAttachStaticSamplers(p, NVG_LAYOUT_COMPUTE, device, function, error)) return nil;
    struct kernel_src *k = &p->_src;
    k->shader = device.shaderCompiler; k->s3 = device.s3;
    k->air = function.air.bytes; k->air_len = function.air.length;
    if (!(k->entry = strdup(function.name.UTF8String))) {
        if (error) *error = NVGMTLError(6, @"no memory for %@", function.name);
        return nil;
    }
    if (tile) { snprintf(k->tile, sizeof k->tile, "%s", tile.UTF8String); snprintf(k->samples, sizeof k->samples, "%u", samples); }
    if (function.fcArgument && !(k->fc = strdup(function.fcArgument.UTF8String))) {
        if (error) *error = NVGMTLError(6, @"no memory for %@", function.name);
        return nil;
    }
    const VkDescriptorSetLayoutCreateInfo *sets[NVG_PIPELINE_SETS]; const VkPushConstantRange *push;
    nvg_device_compute_layout(device.core, sets, &push);
    nvg_s3_layout_id(NVG_PIPELINE_SETS, sets, 1, push, &k->layout_id);
    /* the function's reflection: its own threadgroup memory and [[max_total_threads_per_threadgroup]] (a translation
     * without templates: AIR to NVVM only, no GLVC, no compiler; from the pipeline cache when it holds it) */
    if (stage_in.length && !(k->stage_in = strdup(stage_in.UTF8String))) {
        if (error) *error = NVGMTLError(6, @"no memory for %@", function.name);
        return nil;
    }
    const char *ra[8]; int rn = 0;
    if (k->tile[0]) { ra[rn++] = "--tile"; ra[rn++] = k->tile; ra[rn++] = "--samples"; ra[rn++] = k->samples; }
    if (k->fc) { ra[rn++] = "--fc"; ra[rn++] = k->fc; }
    if (k->stage_in) { ra[rn++] = "--stage-in"; ra[rn++] = k->stage_in; }
    struct nvg_shader_fn rf = { k->air, k->air_len, k->entry, { 0, 0, 0 }, rn, ra };
    struct air2nvvm_info ri;
    char *rerr = NULL;
    if (nvg_shader_function_info(k->shader, &rf, &ri, &rerr)) {
        if (error) *error = NVGMTLError(MTLLibraryErrorCompileFailure, @"compute pipeline %@: %s", function.name,
                                        rerr ? rerr : "air2nvvm refused the function");
        free(rerr);
        return nil;
    }
    uint32_t own_tg = ri.own_shared_bytes, fn_max = ri.max_total_threads;
    const struct nvg_device_caps *caps = device.nvgCaps;
    if (own_tg > caps->max_threadgroup_memory) {
        if (error) *error = NVGMTLError(MTLLibraryErrorCompileFailure, @"compute pipeline %@: %u bytes of threadgroup memory, the device has %u",
                                        function.name, own_tg, (unsigned)caps->max_threadgroup_memory);
        return nil;
    }
    p->_staticTG = own_tg;
    p->_max = caps->max_threads_per_group;
    if (fn_max && fn_max < p->_max) p->_max = fn_max;
    if (max_threads && max_threads < p->_max) p->_max = max_threads;
    if (!(p->_kernel = nvg_kernel_create(device.core, build_variant, k, own_tg))) {
        if (error) *error = NVGMTLError(6, @"no memory for %@", function.name);
        return nil;
    }
    /* one variant now, so a function the compiler refuses fails here and not at its first dispatch; the warp's width
     * is the size most kernels dispatch with, and any other size gets its own variant on first use */
    uint32_t local[3] = { (uint32_t)MIN((NSUInteger)32, p->_max), 1, 1 };
    VkPipeline pipe;
    VkResult r = nvg_kernel_variant(p->_kernel, local, NULL, &pipe);
    if (r) {
        if (error) *error = NVGMTLError(MTLLibraryErrorCompileFailure, @"compute pipeline %@: %s (%d)", function.name,
                                        k->error[0] ? k->error : "refused", r);
        return nil;
    }
    return p;
}
@end

NVGMTLComputePipelineState *NVGMTLMakeComputePipeline(NVGMTLDevice *device, NVGMTLFunction *function, NSString *label,
                                                      NSUInteger maxThreads, NSError **error)
{
    return make(device, function, label, maxThreads, nil, nil, 1, error);
}
NVGMTLComputePipelineState *NVGMTLMakeComputePipelineStageIn(NVGMTLDevice *device, NVGMTLFunction *function, NSString *label,
                                                             NSUInteger maxThreads, NSString *stageIn, NSError **error)
{
    return make(device, function, label, maxThreads, stageIn, nil, 1, error);
}
NVGMTLComputePipelineState *NVGMTLMakeTileKernel(NVGMTLDevice *device, NVGMTLFunction *function, NSUInteger w, NSUInteger h, uint32_t samples,
                                                NSError **error)
{
    return make(device, function, function.name, 0, nil, [NSString stringWithFormat:@"%lux%lu", (unsigned long)w, (unsigned long)h], samples, error);
}
