/* SPDX-License-Identifier: GPL-3.0-only */
/* ws_gpu: WindowServer's pipelines (QuartzCore, SkyLight, CoreImage of the running macOS) on the GPU, through the
 * NVGMetal device of this K1: the jobs of ws_gpu_jobs.py (the same functions, function constants, render states and
 * vertex candidates as the CPU check ws_pipelines.py). Each job: the pipeline (AIR -> NVVM -> NVIDIA's compiler -> S3 ->
 * the driver's vkCreate*), then, unless "pipelines" mode, one dispatch / one draw of 64x64 with every binding the
 * pipeline's reflection lists bound to a zeroed resource of its type; the command buffer must complete without error.
 * A shader that reads a pointer from a buffer is not run (zero pointers would fault): RUN SKIP.
 * usage: ws_gpu <jobs.tsv> <out.tsv> <mode: pipelines|run> <first job> QuartzCore=<metallib> SkyLight=<..> CoreImage=<..>
 * Writes one line per job: "<n>\t<kind>\t<lib>\t<function>\t<detail>\tPIPE OK|FAIL\tRUN OK|FAIL|SKIP|-\t<reason>".
 * Exit 0 = all jobs done; 3 = a command buffer failed (the caller restarts at the next job: a channel error can poison
 * the queue). NVG_MT_BUNDLE=<NVGMetal.bundle> uses that bundle instead of the system device. No sudo, no kexts.
 * WS_GPU_DUMP=<dir> (pixel oracle): sampled textures start from a fixed ramp instead of zeros, and after each job that
 * ran, the shared buffer (first 64 KiB), every writable texture and every color attachment are read back to
 * <dir>/<n>_<k>_<pixelformat>_<w>x<h>.bin; tools/ws_gpu_diff.py compares two such dirs (normal boot against K1). */
#import <Metal/Metal.h>
#import <IOKit/IOKitLib.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

static id<MTLDevice> dev;
static id<MTLCommandQueue> q;
static NSMutableDictionary<NSString *, id<MTLLibrary>> *libs;
static FILE *out;
static const char *dump_dir;            /* WS_GPU_DUMP */
static long cur_n;                      /* job being run */
static NSMutableArray<id<MTLTexture>> *outs;   /* textures to read back after the job */

/* bytes per pixel of the formats ws_gpu makes or the jobs ask for; 0 = not dumped */
static NSUInteger bpp(MTLPixelFormat f)
{
    switch (f) {
    case MTLPixelFormatA8Unorm: case MTLPixelFormatR8Unorm: return 1;
    case MTLPixelFormatR16Float: case MTLPixelFormatRG8Unorm: return 2;
    case MTLPixelFormatRGBA8Unorm: case MTLPixelFormatRGBA8Unorm_sRGB: case MTLPixelFormatBGRA8Unorm: case MTLPixelFormatBGRA8Unorm_sRGB:
    case MTLPixelFormatRGB10A2Unorm: case MTLPixelFormatBGR10A2Unorm: case MTLPixelFormatR32Float: case MTLPixelFormatRG16Float:
    case MTLPixelFormatDepth32Float: return 4;
    case MTLPixelFormatRGBA16Float: case MTLPixelFormatRGBA16Unorm: case MTLPixelFormatRG32Float: return 8;
    case MTLPixelFormatRGBA32Float: case MTLPixelFormatRGBA32Uint: case MTLPixelFormatRGBA32Sint: return 16;
    default: return 0;
    }
}
static NSUInteger slices(id<MTLTexture> t)
{
    NSUInteger n = t.arrayLength;
    if (t.textureType == MTLTextureTypeCube || t.textureType == MTLTextureTypeCubeArray) n *= 6;
    return n;
}
/* float -> half for the ramp's values (normal numbers and zero; no rounding needed: k/64 and k/8 are exact) */
static uint16_t to_half(float f)
{
    uint32_t u; memcpy(&u, &f, 4);
    uint32_t sgn = (u >> 16) & 0x8000, e = (u >> 23) & 0xff, m = u & 0x7fffff;
    if (e == 0) return (uint16_t)sgn;
    return (uint16_t)(sgn | ((e - 112) << 10) | (m >> 13));
}
/* the input ramp: pixel (x, y) of slice z = (x/64, y/64, (z+1)/8, 1) in the texture's own kind of value; zero: all zeros.
 * Every sampled texture is filled: a Private texture starts with whatever the VRAM held, and a shader that loops over a
 * range read through it (CoreImage fbs_slice_trilinear: buffer[texel]..buffer[texel+1]) ran on garbage and hung the GPU
 * (Xid 109 in every ws_gpu run since 12-dic), which no real input does */
static void fill_ramp(id<MTLTexture> t, BOOL zero)
{
    NSUInteger b = bpp(t.pixelFormat), w = t.width, h = t.height, d = t.depth, ns = slices(t);
    if (!b || t.sampleCount > 1) return;
    NSUInteger img = w * h * d * b;
    id<MTLBuffer> src = [dev newBufferWithLength:img * ns options:MTLResourceStorageModeShared];
    uint8_t *p = src.contents;
    if (zero) memset(p, 0, src.length);
    else for (NSUInteger z = 0; z < d * ns; z++) for (NSUInteger y = 0; y < h; y++) for (NSUInteger x = 0; x < w; x++) {
        uint8_t *px = p + ((z * h + y) * w + x) * b;
        float v[4] = {x / 64.f, y / 64.f, (z % 8 + 1) / 8.f, 1.f};
        switch (t.pixelFormat) {
        case MTLPixelFormatRGBA16Float: for (int i = 0; i < 4; i++) { uint16_t hv = to_half(v[i]); memcpy(px + 2 * i, &hv, 2); } break;
        case MTLPixelFormatRGBA32Uint: case MTLPixelFormatRGBA32Sint: { uint32_t u[4] = {(uint32_t)x, (uint32_t)y, (uint32_t)z + 1, 1}; memcpy(px, u, 16); break; }
        case MTLPixelFormatRGBA32Float: memcpy(px, v, 16); break;
        case MTLPixelFormatDepth32Float: { float f = (x + y) / 128.f; memcpy(px, &f, 4); break; }
        default: return;
        }
    }
    id<MTLCommandBuffer> cb = [q commandBuffer];
    id<MTLBlitCommandEncoder> bl = [cb blitCommandEncoder];
    for (NSUInteger s = 0; s < ns; s++)
        [bl copyFromBuffer:src sourceOffset:s * img sourceBytesPerRow:w * b sourceBytesPerImage:w * h * b sourceSize:MTLSizeMake(w, h, d)
                 toTexture:t destinationSlice:s destinationLevel:0 destinationOrigin:MTLOriginMake(0, 0, 0)];
    [bl endEncoding]; [cb commit]; [cb waitUntilCompleted];
}
static void dump_bytes(NSUInteger k, MTLPixelFormat f, NSUInteger w, NSUInteger h, const void *p, size_t len)
{
    char path[1024];
    snprintf(path, sizeof path, "%s/%ld_%lu_%lu_%lux%lu.bin", dump_dir, cur_n, (unsigned long)k, (unsigned long)f, (unsigned long)w, (unsigned long)h);
    FILE *o = fopen(path, "wb"); if (!o) return;
    fwrite(p, 1, len, o); fclose(o);
}
static id<MTLBuffer> zero_buffer(void);
/* after a job that completed: read back the shared buffer and every texture in outs */
static void dump_outputs(void)
{
    if (!dump_dir) return;
    dump_bytes(0, MTLPixelFormatInvalid, 65536, 1, zero_buffer().contents, 65536);
    NSUInteger k = 1;
    for (id<MTLTexture> t in outs) {
        NSUInteger b = bpp(t.pixelFormat), w = t.width, h = t.height, d = t.depth, ns = slices(t);
        if (!b || t.sampleCount > 1) { k++; continue; }
        NSUInteger img = w * h * d * b;
        id<MTLBuffer> dst = [dev newBufferWithLength:img * ns options:MTLResourceStorageModeShared];
        id<MTLCommandBuffer> cb = [q commandBuffer];
        id<MTLBlitCommandEncoder> bl = [cb blitCommandEncoder];
        for (NSUInteger s = 0; s < ns; s++)
            [bl copyFromTexture:t sourceSlice:s sourceLevel:0 sourceOrigin:MTLOriginMake(0, 0, 0) sourceSize:MTLSizeMake(w, h, d)
                       toBuffer:dst destinationOffset:s * img destinationBytesPerRow:w * b destinationBytesPerImage:w * h * b];
        [bl endEncoding]; [cb commit]; [cb waitUntilCompleted];
        if (cb.status == MTLCommandBufferStatusCompleted) dump_bytes(k, t.pixelFormat, w, h * d * ns, dst.contents, img * ns);
        k++;
    }
}

static MTLDataType dtype(NSString *t, size_t *size)
{
    static const struct { const char *n; MTLDataType t; size_t s; } T[] = {
        {"bool", MTLDataTypeBool, 1}, {"char", MTLDataTypeChar, 1}, {"uchar", MTLDataTypeUChar, 1}, {"uchar2", MTLDataTypeUChar2, 2},
        {"uchar3", MTLDataTypeUChar3, 3}, {"uchar4", MTLDataTypeUChar4, 4}, {"short", MTLDataTypeShort, 2}, {"ushort", MTLDataTypeUShort, 2},
        {"int", MTLDataTypeInt, 4}, {"uint", MTLDataTypeUInt, 4}, {"long", MTLDataTypeLong, 8}, {"ulong", MTLDataTypeULong, 8},
        {"half", MTLDataTypeHalf, 2}, {"float", MTLDataTypeFloat, 4}, {"float2", MTLDataTypeFloat2, 8}, {"float3", MTLDataTypeFloat3, 12},
        {"float4", MTLDataTypeFloat4, 16}, {"half2", MTLDataTypeHalf2, 4}, {"half4", MTLDataTypeHalf4, 8}, {"int2", MTLDataTypeInt2, 8},
        {"uint2", MTLDataTypeUInt2, 8}, {"int4", MTLDataTypeInt4, 16}, {"uint4", MTLDataTypeUInt4, 16}};
    for (size_t i = 0; i < sizeof T / sizeof *T; i++) if (!strcmp(t.UTF8String, T[i].n)) { *size = T[i].s; return T[i].t; }
    return MTLDataTypeNone;
}

/* "name|type|value;..." -> constant values; every component of a vector gets the value (0, 1 or 2) */
static MTLFunctionConstantValues *constants(NSString *fc, NSString **why)
{
    MTLFunctionConstantValues *v = [MTLFunctionConstantValues new];
    if ([fc isEqualToString:@"-"]) return v;
    for (NSString *c in [fc componentsSeparatedByString:@";"]) {
        NSArray *p = [c componentsSeparatedByString:@"|"];
        if (p.count != 3) { *why = [NSString stringWithFormat:@"bad constant %@", c]; return nil; }
        size_t sz = 0; MTLDataType t = dtype(p[1], &sz);
        if (t == MTLDataTypeNone) { *why = [NSString stringWithFormat:@"constant type %@ not handled by ws_gpu", p[1]]; return nil; }
        uint8_t b[16] = {0}; int val = [p[2] intValue];
        if (t == MTLDataTypeHalf || t == MTLDataTypeHalf2 || t == MTLDataTypeHalf4) {
            uint16_t h = val == 0 ? 0 : val == 1 ? 0x3c00 : 0x4000;
            for (size_t i = 0; i < sz; i += 2) memcpy(b + i, &h, 2);
        } else if (t == MTLDataTypeFloat || t == MTLDataTypeFloat2 || t == MTLDataTypeFloat3 || t == MTLDataTypeFloat4) {
            float f = (float)val; for (size_t i = 0; i < sz; i += 4) memcpy(b + i, &f, 4);
        } else if (sz == 1 || t == MTLDataTypeUChar2 || t == MTLDataTypeUChar3 || t == MTLDataTypeUChar4) {
            memset(b, val, sz);
        } else if (t == MTLDataTypeShort || t == MTLDataTypeUShort) { uint16_t s = (uint16_t)val; memcpy(b, &s, 2); }
        else if (t == MTLDataTypeLong || t == MTLDataTypeULong) { uint64_t l = (uint64_t)val; memcpy(b, &l, 8); }
        else { uint32_t u = (uint32_t)val; for (size_t i = 0; i < sz; i += 4) memcpy(b + i, &u, 4); }
        [v setConstantValue:b type:t withName:p[0]];
    }
    return v;
}

static id<MTLFunction> fn(NSString *lib, NSString *name, NSString *fc, NSString **why)
{
    id<MTLLibrary> l = libs[lib];
    if (!l) { *why = [NSString stringWithFormat:@"no library %@", lib]; return nil; }
    MTLFunctionConstantValues *v = constants(fc, why);
    if (!v) return nil;
    NSError *e = nil;
    id<MTLFunction> f = [l newFunctionWithName:name constantValues:v error:&e];
    if (!f) *why = [NSString stringWithFormat:@"function %@: %@", name, e.localizedDescription ?: @"nil"];
    return f;
}

/* ---- resources for one binding ------------------------------------------------------------------------------------ */
static BOOL has_pointer(MTLStructType *s, int depth)
{
    if (!s || depth > 4) return NO;
    for (MTLStructMember *m in s.members) {
        if (m.dataType == MTLDataTypePointer || m.dataType == MTLDataTypeTexture || m.dataType == MTLDataTypeSampler) return YES;
        if (m.dataType == MTLDataTypeStruct && has_pointer(m.structType, depth + 1)) return YES;
        if (m.dataType == MTLDataTypeArray && m.arrayType.elementType == MTLDataTypeStruct && has_pointer(m.arrayType.elementStructType, depth + 1)) return YES;
        if (m.dataType == MTLDataTypeArray && (m.arrayType.elementType == MTLDataTypePointer || m.arrayType.elementType == MTLDataTypeTexture)) return YES;
    }
    return NO;
}
static id<MTLBuffer> zero_buffer(void)
{
    static id<MTLBuffer> b;
    if (!b) { b = [dev newBufferWithLength:1 << 20 options:MTLResourceStorageModeShared]; memset(b.contents, 0, b.length); }
    return b;
}
static id<MTLTexture> texture_for(id<MTLTextureBinding> t, BOOL write)
{
    MTLPixelFormat f = MTLPixelFormatRGBA16Float;
    if (t.isDepthTexture) f = MTLPixelFormatDepth32Float;
    else if (t.textureDataType == MTLDataTypeUInt || t.textureDataType == MTLDataTypeUShort) f = MTLPixelFormatRGBA32Uint;
    else if (t.textureDataType == MTLDataTypeInt || t.textureDataType == MTLDataTypeShort) f = MTLPixelFormatRGBA32Sint;
    MTLTextureDescriptor *d = [MTLTextureDescriptor new];
    d.textureType = t.textureType; d.pixelFormat = f; d.width = 64; d.height = 64; d.depth = 1; d.arrayLength = 1;
    if (t.textureType == MTLTextureType1D || t.textureType == MTLTextureType1DArray) d.height = 1;
    if (t.textureType == MTLTextureType3D) d.depth = 4;
    if (t.textureType == MTLTextureTypeCube || t.textureType == MTLTextureTypeCubeArray) d.height = 64;
    if (t.textureType == MTLTextureTypeTextureBuffer) return nil;
    if (t.textureType == MTLTextureType2DMultisample || t.textureType == MTLTextureType2DMultisampleArray) d.sampleCount = 4;
    d.storageMode = MTLStorageModePrivate;
    d.usage = MTLTextureUsageShaderRead | (write ? MTLTextureUsageShaderWrite : 0);
    id<MTLTexture> tex = [dev newTextureWithDescriptor:d];
    if (tex) fill_ramp(tex, !dump_dir);
    if (dump_dir && tex && write) [outs addObject:tex];
    return tex;
}
static id<MTLSamplerState> sampler(void)
{
    static id<MTLSamplerState> s;
    if (!s) { MTLSamplerDescriptor *d = [MTLSamplerDescriptor new]; d.minFilter = d.magFilter = MTLSamplerMinMagFilterLinear; s = [dev newSamplerStateWithDescriptor:d]; }
    return s;
}

typedef void (^bind_fn)(MTLBindingType type, NSUInteger index, id obj, NSUInteger tgsize);
/* binds every binding; returns nil or why it cannot run */
static NSString *bind_all(NSArray<id<MTLBinding>> *bs, bind_fn bind)
{
    for (id<MTLBinding> b in bs) {
        if (!b.used) continue;
        switch (b.type) {
        case MTLBindingTypeBuffer: {
            id<MTLBufferBinding> bb = (id<MTLBufferBinding>)b;
            if (bb.bufferPointerType && has_pointer(bb.bufferStructType, 0)) return [NSString stringWithFormat:@"buffer %lu holds pointers", (unsigned long)b.index];
            if (bb.bufferDataType == MTLDataTypePointer) return [NSString stringWithFormat:@"buffer %lu holds pointers", (unsigned long)b.index];
            bind(b.type, b.index, zero_buffer(), 0); break; }
        case MTLBindingTypeTexture: {
            id<MTLTextureBinding> tb = (id<MTLTextureBinding>)b;
            if (tb.arrayLength > 1) return [NSString stringWithFormat:@"texture array %lu", (unsigned long)b.index];
            id<MTLTexture> t = texture_for(tb, b.access != MTLBindingAccessReadOnly);
            if (!t) return [NSString stringWithFormat:@"texture %lu type %lu not made by ws_gpu", (unsigned long)b.index, (unsigned long)tb.textureType];
            bind(b.type, b.index, t, 0); break; }
        case MTLBindingTypeSampler: bind(b.type, b.index, sampler(), 0); break;
        case MTLBindingTypeThreadgroupMemory: bind(b.type, b.index, nil, ((id<MTLThreadgroupBinding>)b).threadgroupMemoryDataSize); break;
        default: return [NSString stringWithFormat:@"binding %@ of type %ld", b.name, (long)b.type];
        }
    }
    return nil;
}

/* a command buffer that does not complete in 2 s: stop everything (exit 5) — a shader that loops on zeroed data ends in a
 * context-switch timeout (Xid 109), and every further job would pile onto a stuck channel */
static NSString *finish(id<MTLCommandBuffer> cb)
{
    dispatch_semaphore_t s = dispatch_semaphore_create(0);
    [cb addCompletedHandler:^(id<MTLCommandBuffer> c) { (void)c; dispatch_semaphore_signal(s); }];
    [cb commit];
    if (dispatch_semaphore_wait(s, dispatch_time(DISPATCH_TIME_NOW, 2 * NSEC_PER_SEC))) {
        fprintf(stderr, "ws_gpu: command buffer did not complete in 2 s, stopping\n"); return @"HANG";
    }
    if (cb.status == MTLCommandBufferStatusCompleted) return nil;
    return [NSString stringWithFormat:@"command buffer status %ld: %@", (long)cb.status, cb.error.localizedDescription ?: @""];
}

/* ---- one kernel ------------------------------------------------------------------------------------------------- */
static int run_kernel(NSString *lib, NSString *name, NSString *fc, BOOL exec, NSString **pipe, NSString **run, NSString **why)
{
    id<MTLFunction> f = fn(lib, name, fc, why);
    if (!f) { *pipe = @"FAIL"; return 0; }
    NSError *e = nil; MTLComputePipelineReflection *r = nil;
    id<MTLComputePipelineState> p = [dev newComputePipelineStateWithFunction:f options:MTLPipelineOptionBindingInfo | MTLPipelineOptionBufferTypeInfo reflection:&r error:&e];
    if (!p) { *pipe = @"FAIL"; *why = e.localizedDescription ?: @"nil"; return 0; }
    *pipe = @"OK";
    if (!exec) return 0;
    if (!r) { *run = @"SKIP"; *why = @"no reflection"; return 0; }
    id<MTLCommandBuffer> cb = [q commandBuffer];
    id<MTLComputeCommandEncoder> en = [cb computeCommandEncoder];
    [en setComputePipelineState:p];
    NSString *no = bind_all(r.bindings, ^(MTLBindingType t, NSUInteger i, id o, NSUInteger tg) {
        if (t == MTLBindingTypeBuffer) [en setBuffer:o offset:0 atIndex:i];
        else if (t == MTLBindingTypeTexture) [en setTexture:o atIndex:i];
        else if (t == MTLBindingTypeSampler) [en setSamplerState:o atIndex:i];
        else [en setThreadgroupMemoryLength:(tg + 15) & ~15ul atIndex:i]; });
    if (no) { [en endEncoding]; *run = @"SKIP"; *why = no; return 0; }
    NSUInteger w = p.threadExecutionWidth, h = MAX(1, MIN(8, p.maxTotalThreadsPerThreadgroup / w));
    [en dispatchThreadgroups:MTLSizeMake(2, 2, 1) threadsPerThreadgroup:MTLSizeMake(w, h, 1)];
    [en endEncoding];
    NSString *err = finish(cb);
    *run = err ? @"FAIL" : @"OK"; if (err) *why = err; else dump_outputs();
    return !err ? 0 : [err isEqualToString:@"HANG"] ? 5 : 3;
}

/* ---- one render pipeline ---------------------------------------------------------------------------------------- */
static int run_render(NSString *lib, NSString *vname, NSString *vfc, NSString *fname, NSString *ffc, NSString *state, BOOL exec,
                      NSString **pipe, NSString **run, NSString **why)
{
    id<MTLFunction> vf = fn(lib, vname, vfc, why), ff = vf ? fn(lib, fname, ffc, why) : nil;
    if (!vf || !ff) { *pipe = @"FAIL"; return 0; }
    MTLRenderPipelineDescriptor *d = [MTLRenderPipelineDescriptor new];
    d.vertexFunction = vf; d.fragmentFunction = ff;
    NSArray *atts = [state componentsSeparatedByString:@","];
    for (NSUInteger i = 0; i < atts.count; i++) {
        NSArray *a = [atts[i] componentsSeparatedByString:@":"];
        MTLRenderPipelineColorAttachmentDescriptor *c = d.colorAttachments[i];
        c.pixelFormat = (MTLPixelFormat)[a[0] integerValue];
        if ([a[1] intValue]) {
            c.blendingEnabled = YES; c.sourceRGBBlendFactor = c.sourceAlphaBlendFactor = MTLBlendFactorOne;
            c.destinationRGBBlendFactor = c.destinationAlphaBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
        }
    }
    NSError *e = nil; MTLRenderPipelineReflection *r = nil;
    id<MTLRenderPipelineState> p = [dev newRenderPipelineStateWithDescriptor:d options:MTLPipelineOptionBindingInfo | MTLPipelineOptionBufferTypeInfo reflection:&r error:&e];
    if (!p) { *pipe = @"FAIL"; *why = e.localizedDescription ?: @"nil"; return 0; }
    *pipe = @"OK";
    if (!exec) return 0;
    if (!r) { *run = @"SKIP"; *why = @"no reflection"; return 0; }
    MTLRenderPassDescriptor *rp = [MTLRenderPassDescriptor new];
    for (NSUInteger i = 0; i < atts.count; i++) {
        MTLTextureDescriptor *td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:d.colorAttachments[i].pixelFormat width:64 height:64 mipmapped:NO];
        td.usage = MTLTextureUsageRenderTarget; td.storageMode = MTLStorageModePrivate;
        rp.colorAttachments[i].texture = [dev newTextureWithDescriptor:td];
        if (dump_dir && rp.colorAttachments[i].texture) [outs addObject:rp.colorAttachments[i].texture];
        rp.colorAttachments[i].loadAction = MTLLoadActionClear; rp.colorAttachments[i].storeAction = MTLStoreActionStore;
    }
    id<MTLCommandBuffer> cb = [q commandBuffer];
    id<MTLRenderCommandEncoder> en = [cb renderCommandEncoderWithDescriptor:rp];
    [en setRenderPipelineState:p];
    NSString *no = bind_all(r.vertexBindings, ^(MTLBindingType t, NSUInteger i, id o, NSUInteger tg) { (void)tg;
        if (t == MTLBindingTypeBuffer) [en setVertexBuffer:o offset:0 atIndex:i];
        else if (t == MTLBindingTypeTexture) [en setVertexTexture:o atIndex:i];
        else if (t == MTLBindingTypeSampler) [en setVertexSamplerState:o atIndex:i]; });
    if (!no) no = bind_all(r.fragmentBindings, ^(MTLBindingType t, NSUInteger i, id o, NSUInteger tg) { (void)tg;
        if (t == MTLBindingTypeBuffer) [en setFragmentBuffer:o offset:0 atIndex:i];
        else if (t == MTLBindingTypeTexture) [en setFragmentTexture:o atIndex:i];
        else if (t == MTLBindingTypeSampler) [en setFragmentSamplerState:o atIndex:i]; });
    if (no) { [en endEncoding]; *run = @"SKIP"; *why = no; return 0; }
    [en drawPrimitives:MTLPrimitiveTypeTriangleStrip vertexStart:0 vertexCount:4];
    [en endEncoding];
    NSString *err = finish(cb);
    *run = err ? @"FAIL" : @"OK"; if (err) *why = err; else dump_outputs();
    return !err ? 0 : [err isEqualToString:@"HANG"] ? 5 : 3;
}

static void emit(long n, NSArray *c, NSString *detail, NSString *pipe, NSString *run, NSString *why)
{
    fprintf(out, "%ld\t%s\t%s\t%s\t%s\tPIPE %s\tRUN %s\t%s\n", n, [c[0] UTF8String], [c[1] UTF8String], [c[2] UTF8String], detail.UTF8String,
            pipe.UTF8String, run.UTF8String, [[why stringByReplacingOccurrencesOfString:@"\n" withString:@" "] stringByReplacingOccurrencesOfString:@"\t" withString:@" "].UTF8String);
    fflush(out);
}

int main(int argc, char **argv)
{
    @autoreleasepool {
        if (argc < 6) { fprintf(stderr, "usage: ws_gpu jobs.tsv out.tsv pipelines|run first Lib=metallib...\n"); return 2; }
        const char *bp = getenv("NVG_MT_BUNDLE");
        if (bp) {
            NSBundle *b = [NSBundle bundleWithPath:@(bp)]; [b load];
            io_service_t sv = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching("NVGAccelerator"));
            dev = [[[b principalClass] alloc] performSelector:@selector(initWithAcceleratorPort:) withObject:(__bridge id)(void *)(uintptr_t)sv];
        } else dev = MTLCreateSystemDefaultDevice();
        if (!dev) { fprintf(stderr, "ws_gpu: no Metal device\n"); return 2; }
        fprintf(stderr, "ws_gpu: device %s (%s)\n", dev.name.UTF8String, NSStringFromClass([(id)dev class]).UTF8String);
        q = [dev newCommandQueue];
        dump_dir = getenv("WS_GPU_DUMP"); outs = [NSMutableArray new];
        libs = [NSMutableDictionary new];
        for (int i = 5; i < argc; i++) {
            NSArray *kv = [@(argv[i]) componentsSeparatedByString:@"="]; NSError *e = nil;
            id<MTLLibrary> l = [dev newLibraryWithURL:[NSURL fileURLWithPath:kv[1]] error:&e];
            if (!l) { fprintf(stderr, "ws_gpu: library %s: %s\n", argv[i], e.description.UTF8String); return 2; }
            libs[kv[0]] = l;
        }
        BOOL execMode = !strcmp(argv[3], "run"), runAll = getenv("WS_GPU_RUN_ALL") && atoi(getenv("WS_GPU_RUN_ALL"));
        long first = atol(argv[4]);
        NSArray<NSString *> *lines = [[NSString stringWithContentsOfFile:@(argv[1]) encoding:NSUTF8StringEncoding error:nil] componentsSeparatedByString:@"\n"];
        out = fopen(argv[2], "a");
        /* pairs found so far: re-derived from out.tsv on a restart (a P line with PIPE OK at variant zero, state 0) */
        NSMutableDictionary<NSString *, NSString *> *pair = [NSMutableDictionary new];   /* lib/fragment -> candidate index */
        NSMutableSet<NSString *> *pairedVerts = [NSMutableSet new];
        NSString *prev = [NSString stringWithContentsOfFile:@(argv[2]) encoding:NSUTF8StringEncoding error:nil];
        for (NSString *l in [prev componentsSeparatedByString:@"\n"]) {
            NSArray *c = [l componentsSeparatedByString:@"\t"];
            if (c.count > 6 && [c[1] isEqualToString:@"P"] && [c[5] isEqualToString:@"PIPE OK"]) {
                NSArray *dd = [c[4] componentsSeparatedByString:@" "];   /* "cand=<i> vertex=<v> ..." */
                NSString *key = [NSString stringWithFormat:@"%@/%@", c[2], c[3]];
                if (!pair[key]) { pair[key] = [dd[0] substringFromIndex:5]; [pairedVerts addObject:[NSString stringWithFormat:@"%@/%@", c[2], [dd[1] substringFromIndex:7]]]; }
            }
        }
        int rc = 0;
        for (long n = first; n < (long)lines.count && !rc; n++) {
            NSArray<NSString *> *c = [lines[n] componentsSeparatedByString:@"\t"];
            if (c.count < 5) continue;
            if (getenv("WS_GPU_ONLY") && ![c[2] isEqualToString:@(getenv("WS_GPU_ONLY"))]) continue;
            NSString *pipe = @"-", *run = @"-", *why = @"";
            NSString *var = [c[0] isEqualToString:@"V"] ? c[4] : c[0].length && [c[0] isEqualToString:@"P"] ? c[5] : c[3];
            NSString *st = [c[0] isEqualToString:@"P"] ? c[8] : @"80:1";
            BOOL exec = execMode && (runAll || (([var isEqualToString:@"zero"] || [var isEqualToString:@"none"]) && ([st isEqualToString:@"80:1"] || [st isEqualToString:@"103:0"])));
            @autoreleasepool {
                /* every job starts from zeros: the shared buffer is bound read-write, and an earlier kernel's output left in it
                 * (counts, strides) made later kernels run on garbage (the three "hangs" of 12-dic did not reproduce alone) */
                memset(zero_buffer().contents, 0, zero_buffer().length);
                cur_n = n; [outs removeAllObjects];
                if ([c[0] isEqualToString:@"K"]) {
                    rc = run_kernel(c[1], c[2], c[4], exec, &pipe, &run, &why);
                    emit(n, @[@"K", c[1], c[2]], [NSString stringWithFormat:@"%@", c[3]], pipe, run, why);
                } else if ([c[0] isEqualToString:@"P"]) {
                    NSString *key = [NSString stringWithFormat:@"%@/%@", c[1], c[2]];
                    NSString *chosen = pair[key];
                    if (chosen && ![chosen isEqualToString:c[3]]) continue;        /* another candidate is the pair */
                    BOOL probe = !chosen;
                    if (probe && !([c[5] isEqualToString:@"zero"] || [c[5] isEqualToString:@"none"])) continue;  /* only variant zero tries a candidate */
                    if (probe && ![c[8] isEqualToString:@"80:1"] && ![c[8] isEqualToString:@"103:0"]) continue;
                    rc = run_render(c[1], c[4], c[6], c[2], c[7], c[8], exec, &pipe, &run, &why);
                    NSRange fr = [why rangeOfString:@"reads [[color("];
                    if (rc == 3 && fr.location != NSNotFound) {   /* framebuffer fetch: the pass needs attachments 0..n; again with n+1 of the same format */
                        int need = [[why substringFromIndex:fr.location + fr.length] intValue] + 1;
                        NSMutableArray *a = [NSMutableArray array];
                        for (int i = 0; i < need; i++) [a addObject:[c[8] componentsSeparatedByString:@","][0]];
                        pipe = @"-"; run = @"-"; why = @"";
                        rc = run_render(c[1], c[4], c[6], c[2], c[7], [a componentsJoinedByString:@","], exec, &pipe, &run, &why);
                        why = [NSString stringWithFormat:@"(%d attachments for [[color(n)]]) %@", need, why];
                    }
                    if (probe && [pipe isEqualToString:@"OK"]) { pair[key] = c[3]; [pairedVerts addObject:[NSString stringWithFormat:@"%@/%@", c[1], c[4]]]; }
                    if (probe && ![pipe isEqualToString:@"OK"]) why = [@"(candidate) " stringByAppendingString:why];
                    emit(n, @[@"P", c[1], c[2]], [NSString stringWithFormat:@"cand=%@ vertex=%@ %@ %@", c[3], c[4], c[5], c[8]], pipe, run, why);
                } else if ([c[0] isEqualToString:@"V"]) {
                    if ([pairedVerts containsObject:[NSString stringWithFormat:@"%@/%@", c[1], c[2]]]) continue;
                    rc = run_render(c[1], c[2], c[5], c[3], c[6], c[7], exec, &pipe, &run, &why);
                    emit(n, @[@"V", c[1], c[2]], [NSString stringWithFormat:@"fragment=%@ %@", c[3], c[4]], pipe, run, why);
                }
            }
        }
        fclose(out);
        if (rc) _exit(rc);   /* no driver teardown on a stuck channel */
        return rc;
    }
}
