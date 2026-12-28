/* SPDX-License-Identifier: GPL-3.0-only */
/* NVGMetal frontal: Apple's OpenGL renderer (GLEngine + AppleMetalOpenGLRenderer) on this device.
 *
 * Apple's GL-on-Metal makes its shaders as Apple function objects that carry GL IR (bitcodeType 1) and, once
 * specialized for a draw's state, "plugin data". On Apple's own drivers the compiler service lowers that pair to AIR.
 * NVGMetal has no compiler service, so the lowering runs in process with Apple's own code: the GL plugin of the
 * renderer (libGLDPlugin<N>, oglCodeGenServiceGenerateIRWithPluginDataAndPluginReturnData) and the LLVM of the
 * GPU compiler of the same build (GPUCompiler.framework Versions/<N>/Libraries/libLLVM). Its output is an AIR module,
 * which becomes an NVGMTLFunction and follows the usual AIR -> NVVM -> S3 route. The plugin's return data goes to the
 * pipeline's reflection (vertexPluginReturnData / fragmentPluginReturnData), where the renderer reads it.
 * Before this file every GL pipeline was refused ("a function of another device") and GL apps showed only their
 * clears (Chess: a white window, K1 12-dic). NVG_GL_BRIDGE=0 refuses them again. Nothing is simulated: a function
 * that cannot be lowered refuses its pipeline with the reason. */
#import "NVGMetal.h"
#import "NVGMTLGL.h"
#import <CommonCrypto/CommonDigest.h>
#import <objc/message.h>
#import <objc/runtime.h>
#include <dlfcn.h>
#include <os/lock.h>

@interface NVGMTLFunction (NVGMTLGLInit)
- (instancetype)initWithDevice:(NVGMTLDevice *)device name:(NSString *)name type:(MTLFunctionType)type air:(NSData *)air
                            fc:(NSString *)fc;
@end

typedef void *(*gl_gen_fn)(void *ctx, const void *ir, size_t ir_len, void *pd, size_t pd_len, void **ret, size_t *ret_len);
static struct {
    void *(*ctx_create)(void);
    void (*ctx_dispose)(void *);
    void (*mod_dispose)(void *);
    void *(*write_bc)(void *);
    const char *(*buf_start)(void *);
    size_t (*buf_size)(void *);
    void (*buf_dispose)(void *);
    void *(*first_fn)(void *);
    void *(*next_fn)(void *);
    int (*is_decl)(void *);
    const char *(*value_name)(void *, size_t *);
    unsigned (*md_count)(void *, const char *);
    void (*md_ops)(void *, const char *, void **);
    unsigned (*node_count)(void *);
    void (*node_ops)(void *, void **);
    gl_gen_fn gen;
} G;
static char g_why[256];
static char kRetKey, kReflV, kReflF;

/* The renderer's plugin and the GPU compiler of the same Metal build. Both live in the shared cache, so dlopen of the
 * path works without a file. NVG_GL_PLUGIN_VERSION picks the build; otherwise the known ones are tried in order. */
static int gl_ready(void)
{
    static dispatch_once_t once;
    static int ready;
    dispatch_once(&once, ^{
        static const char *const known[] = { "32023", "32024", "32025", "31001", "32001" };
        const char *env = getenv("NVG_GL_PLUGIN_VERSION");
        void *llvm = NULL, *plug = NULL;
        const char *ver = NULL;
        for (size_t i = 0; i < (env ? 1 : sizeof known / sizeof *known) && !plug; i++) {
            const char *v = env ? env : known[i];
            char lp[256], pp[256];
            snprintf(lp, sizeof lp, "/System/Library/PrivateFrameworks/GPUCompiler.framework/Versions/%s/Libraries/libLLVM.dylib", v);
            snprintf(pp, sizeof pp, "/System/Library/Extensions/AppleMetalOpenGLRenderer.bundle/Contents/PlugIns/libGLDPlugin%s.dylib", v);
            void *l = dlopen(lp, RTLD_NOW | RTLD_LOCAL);
            void *p = l ? dlopen(pp, RTLD_NOW | RTLD_LOCAL) : NULL;
            if (p) { llvm = l; plug = p; ver = v; }
        }
        if (!plug) { snprintf(g_why, sizeof g_why, "no GL plugin and GPU compiler pair could be opened (%s)", dlerror() ?: "dlopen failed"); NVGMTLLog("GL: %s", g_why); return; }
        G.ctx_create = dlsym(llvm, "LLVMContextCreate");
        G.ctx_dispose = dlsym(llvm, "LLVMContextDispose");
        G.mod_dispose = dlsym(llvm, "LLVMDisposeModule");
        G.write_bc = dlsym(llvm, "LLVMWriteBitcodeToMemoryBuffer");
        G.buf_start = dlsym(llvm, "LLVMGetBufferStart");
        G.buf_size = dlsym(llvm, "LLVMGetBufferSize");
        G.buf_dispose = dlsym(llvm, "LLVMDisposeMemoryBuffer");
        G.first_fn = dlsym(llvm, "LLVMGetFirstFunction");
        G.next_fn = dlsym(llvm, "LLVMGetNextFunction");
        G.is_decl = dlsym(llvm, "LLVMIsDeclaration");
        G.value_name = dlsym(llvm, "LLVMGetValueName2");
        G.md_count = dlsym(llvm, "LLVMGetNamedMetadataNumOperands");
        G.md_ops = dlsym(llvm, "LLVMGetNamedMetadataOperands");
        G.node_count = dlsym(llvm, "LLVMGetMDNodeNumOperands");
        G.node_ops = dlsym(llvm, "LLVMGetMDNodeOperands");
        void (*init)(void) = dlsym(plug, "oglCodeGenServiceInitialize");
        G.gen = (gl_gen_fn)dlsym(plug, "oglCodeGenServiceGenerateIRWithPluginDataAndPluginReturnData");
        if (!G.ctx_create || !G.ctx_dispose || !G.mod_dispose || !G.write_bc || !G.buf_start || !G.buf_size || !G.buf_dispose
            || !G.first_fn || !G.next_fn || !G.is_decl || !G.value_name || !init || !G.gen) {
            snprintf(g_why, sizeof g_why, "a symbol is missing from libLLVM %s or libGLDPlugin%s", ver, ver);
            NVGMTLLog("GL: %s", g_why);
            return;
        }
        init();
        ready = 1;
        NVGMTLLog("GL: in-process lowering ready (libGLDPlugin%s + GPUCompiler %s libLLVM)", ver, ver);
    });
    return ready;
}

/* The module's entry: the function the stage's named metadata (air.vertex / air.fragment / air.kernel) names first,
 * else the only defined function that is not an intrinsic. */
static NSString *gl_entry(void *mod, const char *stage_md)
{
    if (G.md_count && G.md_ops && G.node_count && G.node_ops) {
        unsigned n = G.md_count(mod, stage_md);
        if (n) {
            void **ops = calloc(n, sizeof *ops);
            G.md_ops(mod, stage_md, ops);
            void *node = ops[0];
            free(ops);
            unsigned k = node ? G.node_count(node) : 0;
            if (k) {
                void **v = calloc(k, sizeof *v);
                G.node_ops(node, v);
                size_t len = 0;
                const char *name = v[0] ? G.value_name(v[0], &len) : NULL;
                free(v);
                if (name && len) return [[NSString alloc] initWithBytes:name length:len encoding:NSUTF8StringEncoding];
            }
        }
    }
    NSString *found = nil;
    for (void *f = G.first_fn(mod); f; f = G.next_fn(f)) {
        if (G.is_decl(f)) continue;
        size_t len = 0;
        const char *name = G.value_name(f, &len);
        if (!name || !len || !strncmp(name, "air.", 4) || !strncmp(name, "llvm.", 5)) continue;
        if (found) return nil;   /* more than one: the metadata had to say */
        found = [[NSString alloc] initWithBytes:name length:len encoding:NSUTF8StringEncoding];
    }
    return found;
}

/* GL IR + plugin data -> AIR bitcode, its entry name and the plugin's return data */
static NSData *gl_lower(NSData *ir, NSData *pd, const char *stage_md, NSString **entry, NSData **ret_data, NSString **why)
{
    if (!gl_ready()) { *why = [NSString stringWithUTF8String:g_why]; return nil; }
    static os_unfair_lock lock = OS_UNFAIR_LOCK_INIT;   /* the plugin's state is process-wide */
    os_unfair_lock_lock(&lock);
    void *ctx = G.ctx_create(), *ret = NULL;
    size_t ret_len = 0;
    void *mod = G.gen(ctx, ir.bytes, ir.length, (void *)pd.bytes, pd.length, &ret, &ret_len);
    NSData *bc = nil;
    if (mod) {
        *entry = gl_entry(mod, stage_md);
        void *mb = G.write_bc(mod);
        if (mb) { bc = [NSData dataWithBytes:G.buf_start(mb) length:G.buf_size(mb)]; G.buf_dispose(mb); }
        G.mod_dispose(mod);
    }
    if (ret && ret_len) *ret_data = [NSData dataWithBytes:ret length:ret_len];
    free(ret);
    G.ctx_dispose(ctx);
    os_unfair_lock_unlock(&lock);
    if (!mod) *why = @"the GL plugin returned no module";
    else if (!bc) *why = @"the GL plugin's module would not serialize";
    else if (!*entry) { *why = @"the GL plugin's module names no entry"; bc = nil; }
    return bc;
}

static int bridge_on(void)
{
    const char *e = getenv("NVG_GL_BRIDGE");
    return !(e && e[0] == '0');
}

BOOL NVGMTLGLIsAppleFunction(id f)
{
    if (!f || [f isKindOfClass:[NVGMTLFunction class]]) return NO;
    SEL bt = sel_registerName("bitcodeType"), bd = sel_registerName("bitcodeDataInternal");
    if (![f respondsToSelector:bt] || ![f respondsToSelector:bd]) return NO;
    return ((unsigned char (*)(id, SEL))objc_msgSend)(f, bt) == 1;
}

static id<MTLFunction> gl_function(NVGMTLDevice *device, id f, NSError **error)
{
    if (!NVGMTLGLIsAppleFunction(f)) return f;
    if (!bridge_on()) { if (error) *error = NVGMTLError(MTLLibraryErrorUnsupported, @"GL: bridge off (NVG_GL_BRIDGE=0)"); return nil; }
    id iro = ((id (*)(id, SEL))objc_msgSend)(f, sel_registerName("bitcodeDataInternal"));
    NSData *ir = [iro isKindOfClass:[NSData class]] ? [NSData dataWithData:iro] : nil;
    SEL pds = sel_registerName("pluginData");
    id pdo = [f respondsToSelector:pds] ? ((id (*)(id, SEL))objc_msgSend)(f, pds) : nil;
    NSData *pd = [pdo isKindOfClass:[NSData class]] ? pdo : nil;
    MTLFunctionType ft = [(id<MTLFunction>)f functionType];
    const char *stage = ft == MTLFunctionTypeVertex ? "vertex" : ft == MTLFunctionTypeFragment ? "fragment" : NULL;
    if (!ir.length || !pd || !stage) {
        if (error) *error = NVGMTLError(MTLLibraryErrorUnsupported, @"GL: function not lowerable (GL IR %lu B, plugin data %s, type %lu)",
                                        (unsigned long)ir.length, pd ? "present" : "missing", (unsigned long)ft);
        return nil;
    }
    /* one lowering per (stage, IR, plugin data): the renderer asks again for every pipeline of the same program */
    unsigned char h[CC_SHA256_DIGEST_LENGTH];
    CC_SHA256_CTX c;
    CC_SHA256_Init(&c);
    CC_SHA256_Update(&c, stage, (CC_LONG)strlen(stage));
    CC_SHA256_Update(&c, ir.bytes, (CC_LONG)ir.length);
    CC_SHA256_Update(&c, pd.bytes, (CC_LONG)pd.length);
    CC_SHA256_Final(h, &c);
    NSData *key = [NSData dataWithBytes:h length:sizeof h];
    static NSMutableDictionary *cache;
    static os_unfair_lock lock = OS_UNFAIR_LOCK_INIT;
    static dispatch_once_t once;
    dispatch_once(&once, ^{ cache = [NSMutableDictionary new]; });
    os_unfair_lock_lock(&lock);
    id hit = cache[key];
    os_unfair_lock_unlock(&lock);
    if (hit && [hit device] == device) return hit;

    NSString *why = nil, *entry = nil;
    NSData *ret = nil;
    char md[32];
    snprintf(md, sizeof md, "air.%s", stage);
    NSData *bc = gl_lower(ir, pd, md, &entry, &ret, &why);
    if (!bc) { if (error) *error = NVGMTLError(MTLLibraryErrorCompileFailure, @"GL: %s lowering failed: %@", stage, why); return nil; }
    NVGMTLFunction *mine = [[NVGMTLFunction alloc] initWithDevice:device name:entry type:ft air:bc fc:nil];
    if (!mine) { if (error) *error = NVGMTLError(MTLLibraryErrorInternal, @"GL: no memory"); return nil; }
    if (ret) objc_setAssociatedObject(mine, &kRetKey, ret, OBJC_ASSOCIATION_RETAIN);
    static int said;
    if (__atomic_fetch_add(&said, 1, __ATOMIC_RELAXED) < 16)
        NVGMTLLog("GL: %s %s lowered in process (GL IR %lu B + plugin data %lu B -> %lu B AIR, return data %lu B)", stage,
                  entry.UTF8String, (unsigned long)ir.length, (unsigned long)pd.length, (unsigned long)bc.length, (unsigned long)ret.length);
    os_unfair_lock_lock(&lock);
    if (cache.count >= 4096) [cache removeAllObjects];
    cache[key] = mine;
    os_unfair_lock_unlock(&lock);
    return mine;
}

MTLRenderPipelineDescriptor *NVGMTLGLRewriteDescriptor(NVGMTLDevice *device, MTLRenderPipelineDescriptor *d, NSError **error)
{
    id v = d.vertexFunction, f = d.fragmentFunction;
    if (!NVGMTLGLIsAppleFunction(v) && !NVGMTLGLIsAppleFunction(f)) return d;
    id<MTLFunction> v2 = gl_function(device, v, error);
    if (v && !v2) return nil;
    id<MTLFunction> f2 = gl_function(device, f, error);
    if (f && !f2) return nil;
    /* a copy: the renderer keys its own pipelines by the descriptor it passed */
    MTLRenderPipelineDescriptor *c = [d copy];
    c.vertexFunction = v2;
    c.fragmentFunction = f2;
    return c;
}

BOOL NVGMTLGLHasReturnData(MTLRenderPipelineDescriptor *d)
{
    return (d.vertexFunction && objc_getAssociatedObject(d.vertexFunction, &kRetKey))
        || (d.fragmentFunction && objc_getAssociatedObject(d.fragmentFunction, &kRetKey));
}

void NVGMTLGLTagReflection(id reflection, MTLRenderPipelineDescriptor *d)
{
    if (!reflection) return;
    id v = d.vertexFunction ? objc_getAssociatedObject(d.vertexFunction, &kRetKey) : nil;
    id f = d.fragmentFunction ? objc_getAssociatedObject(d.fragmentFunction, &kRetKey) : nil;
    if (v) objc_setAssociatedObject(reflection, &kReflV, v, OBJC_ASSOCIATION_RETAIN);
    if (f) objc_setAssociatedObject(reflection, &kReflF, f, OBJC_ASSOCIATION_RETAIN);
}
NSData *NVGMTLGLVertexReturnData(id reflection) { return objc_getAssociatedObject(reflection, &kReflV); }
NSData *NVGMTLGLFragmentReturnData(id reflection) { return objc_getAssociatedObject(reflection, &kReflF); }
