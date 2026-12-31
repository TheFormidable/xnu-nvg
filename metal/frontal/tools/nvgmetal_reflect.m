/* SPDX-License-Identifier: GPL-3.0-only */
/* nvgmetal_reflect BUNDLE [SERVICE]: reflection and object answers engines read before they draw, on NVGMetal.bundle
 * loaded by path (nothing installed). Rows of docs/COMPORTAMIENTOS-REFERENCIA.md:
 *   SEL-001  vertexAttributes of a vertex function with 3 [[attribute(n)]] inputs: 3 objects, indices and types;
 *            stageInputAttributes of a kernel's [[stage_in]]
 *   C-119    reflection of depth2d<float>: textureType 2D, textureDataType Float, isDepthTexture; a depth texture inside
 *            an argument buffer has a textureReferenceType
 *   C-120    [encoder commandBuffer] of every encoder kind is its command buffer; a struct member array keeps its length
 *   C-175    the device's properties: no object-valued one is nil
 *   SEL-002  bufferPointerType of an argument buffer (elementIsArgumentBuffer) and of a device float *
 *   SEL-003  gpuCoreCount, dedicatedMemorySize, getTimestampFrequency non-zero; areBarycentricCoordsSupported = the claim
 *   C-028    reflection asked again through new function objects of one library: its kept answer (same array, fast)
 * Last line: NVGMETAL_REFLECT PASS or FAIL. GPU work: run only in a GPU window (falta GPU). */
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <IOKit/IOKitLib.h>
#import <objc/message.h>
#import <objc/runtime.h>
#include <stdio.h>

static int fails;
static void check(int ok, NSString *what)
{
    printf("%s %s\n", ok ? "PASS" : "FAIL", what.UTF8String);
    if (!ok) fails++;
}

static NSString *const kSrc = @
    "#include <metal_stdlib>\n"
    "using namespace metal;\n"
    "struct VIn { float3 pos [[attribute(0)]]; half4 color [[attribute(1)]]; uint2 id [[attribute(2)]]; };\n"
    "struct VOut { float4 p [[position]]; half4 c; };\n"
    "vertex VOut vmain(VIn in [[stage_in]]) { VOut o; o.p = float4(in.pos, float(in.id.x)); o.c = in.color; return o; }\n"
    "struct KIn { float2 a [[attribute(4)]]; };\n"
    "kernel void kstage(KIn in [[stage_in]], device float *o [[buffer(0)]], uint i [[thread_position_in_grid]]) { o[i] = in.a.x; }\n"
    "struct Inner { float v[7]; };\n"
    "struct Args { depth2d<float> shadow [[id(0)]]; array<texture2d<half>, 3> tex [[id(1)]]; };\n"
    "kernel void kdepth(depth2d<float> d [[texture(0)]], constant Args &args [[buffer(1)]], constant Inner &u [[buffer(2)]],\n"
    "                   device float *o [[buffer(0)]], uint i [[thread_position_in_grid]])\n"
    "{ o[i] = d.read(uint2(i, 0)) + args.shadow.read(uint2(0, 0)) + float(args.tex[1].read(uint2(0, 0)).x) + u.v[i % 7]; }\n"
    "kernel void kdread(depth2d<float> d [[texture(0)]], device float *o [[buffer(0)]], uint i [[thread_position_in_grid]])\n"
    "{ o[i] = d.read(uint2(i % 4, i / 4)); }\n";

int main(int argc, char **argv)
{
    @autoreleasepool {
        if (argc < 2) { fprintf(stderr, "usage: %s NVGMetal.bundle [service]\n", argv[0]); return 2; }
        const char *svc_name = argc > 2 ? argv[2] : "NVGAccelerator";
        NSError *err = nil;
        NSBundle *bundle = [NSBundle bundleWithPath:@(argv[1])];
        if (!bundle || ![bundle loadAndReturnError:&err]) { printf("NVGMETAL_REFLECT FAIL bundle: %s\n", err.localizedDescription.UTF8String); return 1; }
        io_service_t svc = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching(svc_name));
        if (!svc) { printf("NVGMETAL_REFLECT FAIL no %s service\n", svc_name); return 1; }
        id<MTLDevice> d = [[bundle.principalClass alloc] performSelector:@selector(initWithAcceleratorPort:) withObject:(__bridge id)(void *)(uintptr_t)svc];
        IOObjectRelease(svc);
        if (!d) { printf("NVGMETAL_REFLECT FAIL NVGMTLDevice refused\n"); return 1; }
        id<MTLLibrary> lib = [d newLibraryWithSource:kSrc options:[MTLCompileOptions new] error:&err];
        if (!lib) { printf("NVGMETAL_REFLECT FAIL library: %s\n", err.localizedDescription.UTF8String); return 1; }

        /* SEL-001 */
        id<MTLFunction> v = [lib newFunctionWithName:@"vmain"];
        NSArray<MTLVertexAttribute *> *va = v.vertexAttributes;
        check(va.count == 3, [NSString stringWithFormat:@"SEL-001 vertexAttributes: %lu (want 3)", (unsigned long)va.count]);
        if (va.count == 3) {
            check(va[0].attributeIndex == 0 && va[0].attributeType == MTLDataTypeFloat3 && va[0].isActive, @"SEL-001 attribute 0 float3");
            check(va[1].attributeIndex == 1 && va[1].attributeType == MTLDataTypeHalf4, @"SEL-001 attribute 1 half4");
            check(va[2].attributeIndex == 2 && va[2].attributeType == MTLDataTypeUInt2, @"SEL-001 attribute 2 uint2");
        }
        /* C-028: reflection of the same function asked again through a new function object is the library's kept answer
         * (the same array), not made again from the AIR */
        {
            id<MTLFunction> v2 = [lib newFunctionWithName:@"vmain"];
            NSDate *t0 = [NSDate date];
            NSArray *again = nil;
            for (int k = 0; k < 200; k++) again = [lib newFunctionWithName:@"vmain"].vertexAttributes;
            double ms = -[t0 timeIntervalSinceNow] * 1000.0;
            check(v2.vertexAttributes == va && again == va, @"C-028 vertexAttributes kept by the library");
            check(ms < 200.0, [NSString stringWithFormat:@"C-028 200 reflections of a new function object: %.1f ms (< 200)", ms]);
        }
        id<MTLFunction> ks = [lib newFunctionWithName:@"kstage"];
        NSArray<MTLAttribute *> *sa = ks.stageInputAttributes;
        check(sa.count == 1 && sa[0].attributeIndex == 4 && sa[0].attributeType == MTLDataTypeFloat2, @"SEL-001 stageInputAttributes");

        /* C-119, C-120 (struct array length) */
        id<MTLFunction> kd = [lib newFunctionWithName:@"kdepth"];
        MTLComputePipelineReflection *refl = nil;
        id<MTLComputePipelineState> ps = [d newComputePipelineStateWithFunction:kd options:MTLPipelineOptionBindingInfo reflection:&refl error:&err];
        check(ps != nil, [NSString stringWithFormat:@"kdepth pipeline %@", err.localizedDescription ?: @""]);
        {   /* a depth read gives each texel's value (macOS 26's AIR has one more operand before the coordinate) */
            id<MTLComputePipelineState> pr = [d newComputePipelineStateWithFunction:[lib newFunctionWithName:@"kdread"] error:&err];
            MTLTextureDescriptor *td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatDepth32Float width:4 height:4 mipmapped:NO];
            td.storageMode = MTLStorageModePrivate; td.usage = MTLTextureUsageShaderRead;
            id<MTLTexture> dt = [d newTextureWithDescriptor:td];
            float in[16];
            for (int i = 0; i < 16; i++) in[i] = (float)i / 16.0f;
            id<MTLBuffer> src = [d newBufferWithBytes:in length:sizeof in options:MTLResourceStorageModeShared];
            id<MTLBuffer> out = [d newBufferWithLength:sizeof in options:MTLResourceStorageModeShared];
            id<MTLCommandBuffer> cb = [[d newCommandQueue] commandBuffer];
            id<MTLBlitCommandEncoder> bl = [cb blitCommandEncoder];
            [bl copyFromBuffer:src sourceOffset:0 sourceBytesPerRow:16 sourceBytesPerImage:64 sourceSize:MTLSizeMake(4, 4, 1)
                     toTexture:dt destinationSlice:0 destinationLevel:0 destinationOrigin:MTLOriginMake(0, 0, 0)];
            [bl endEncoding];
            id<MTLComputeCommandEncoder> ce = [cb computeCommandEncoder];
            if (pr) { [ce setComputePipelineState:pr]; [ce setTexture:dt atIndex:0]; [ce setBuffer:out offset:0 atIndex:0];
                      [ce dispatchThreads:MTLSizeMake(16, 1, 1) threadsPerThreadgroup:MTLSizeMake(16, 1, 1)]; }
            [ce endEncoding]; [cb commit]; [cb waitUntilCompleted];
            check(pr && !memcmp(out.contents, in, sizeof in), [NSString stringWithFormat:@"depth2d read values (%.3f %.3f %.3f, want 0.000 0.312 0.938)",
                  ((float *)out.contents)[0], ((float *)out.contents)[5], ((float *)out.contents)[15]]);
        }
        for (id<MTLBinding> b in refl.bindings) {
            if (b.type == MTLBindingTypeTexture && b.index == 0) {
                id<MTLTextureBinding> t = (id<MTLTextureBinding>)b;
                check(t.textureType == MTLTextureType2D && t.textureDataType == MTLDataTypeFloat && t.isDepthTexture, @"C-119 depth2d<float> binding");
            }
            if (b.type == MTLBindingTypeBuffer && b.index == 1) {
                MTLPointerType *pt = ((id<MTLBufferBinding>)b).bufferPointerType;
                check(pt && pt.elementIsArgumentBuffer && pt.elementType == MTLDataTypeStruct && pt.dataSize > 0,
                      [NSString stringWithFormat:@"SEL-002 argument buffer pointer type (isAB %d, size %lu)", (int)pt.elementIsArgumentBuffer,
                                                 (unsigned long)pt.dataSize]);
                MTLStructType *st = ((id<MTLBufferBinding>)b).bufferStructType;
                MTLStructMember *sh = [st memberByName:@"shadow"], *tx = [st memberByName:@"tex"];
                MTLTextureReferenceType *r = sh.textureReferenceType;
                check(r && r.textureType == MTLTextureType2D && r.textureDataType == MTLDataTypeFloat && r.isDepthTexture, @"C-119 depth2d in an argument buffer");
                check(tx.arrayType.arrayLength == 3 && tx.arrayType.elementTextureReferenceType.textureDataType == MTLDataTypeHalf,
                      [NSString stringWithFormat:@"C-119 texture array in an argument buffer (member %d dataType %lu offset %lu, array %d length %lu stride %lu element %lu, ref %d dataType %lu; members:%@)",
                       tx != nil, (unsigned long)tx.dataType, (unsigned long)tx.offset, tx.arrayType != nil, (unsigned long)tx.arrayType.arrayLength,
                       (unsigned long)tx.arrayType.stride, (unsigned long)tx.arrayType.elementType, tx.arrayType.elementTextureReferenceType != nil,
                       (unsigned long)tx.arrayType.elementTextureReferenceType.textureDataType,
                       [[st.members valueForKey:@"name"] componentsJoinedByString:@","]]);
            }
            if (b.type == MTLBindingTypeBuffer && b.index == 0) {
                MTLPointerType *pt = ((id<MTLBufferBinding>)b).bufferPointerType;
                check(pt && !pt.elementIsArgumentBuffer && pt.elementType == MTLDataTypeFloat && pt.dataSize == 4 && pt.alignment == 4,
                      @"SEL-002 device float * pointer type");
            }
            if (b.type == MTLBindingTypeBuffer && b.index == 2) {
                MTLStructMember *m = [((id<MTLBufferBinding>)b).bufferStructType memberByName:@"v"];
                check(m.arrayType.arrayLength == 7, @"C-120 struct array length");
            }
        }

        /* C-120: every encoder answers its command buffer */
        id<MTLCommandQueue> q = [d newCommandQueue];
        id<MTLCommandBuffer> cb = [q commandBuffer];
        id e = [cb computeCommandEncoder];
        check([e respondsToSelector:@selector(commandBuffer)] && [e commandBuffer] == cb, @"C-120 compute encoder commandBuffer");
        [e endEncoding];
        e = [cb blitCommandEncoder];
        check([e respondsToSelector:@selector(commandBuffer)] && [e commandBuffer] == cb, @"C-120 blit encoder commandBuffer");
        [e endEncoding];
        MTLTextureDescriptor *td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm width:16 height:16 mipmapped:NO];
        td.usage = MTLTextureUsageRenderTarget; td.storageMode = MTLStorageModePrivate;
        MTLRenderPassDescriptor *rp = [MTLRenderPassDescriptor renderPassDescriptor];
        rp.colorAttachments[0].texture = [d newTextureWithDescriptor:td];
        rp.colorAttachments[0].loadAction = MTLLoadActionClear; rp.colorAttachments[0].storeAction = MTLStoreActionStore;
        e = [cb renderCommandEncoderWithDescriptor:rp];
        check([e respondsToSelector:@selector(commandBuffer)] && [e commandBuffer] == cb, @"C-120 render encoder commandBuffer");
        [e endEncoding];
        id<MTLParallelRenderCommandEncoder> pe = [cb parallelRenderCommandEncoderWithDescriptor:rp];
        id sub = [pe renderCommandEncoder];
        check([(id)pe commandBuffer] == cb && [sub commandBuffer] == cb, @"C-120 parallel render encoder and sub-encoder commandBuffer");
        [sub endEncoding]; [pe endEncoding];
        [cb commit]; [cb waitUntilCompleted];

        /* SEL-003: device information SPI answered with the card's figures */
        {
            SEL sc = sel_registerName("gpuCoreCount"), sm = sel_registerName("dedicatedMemorySize"), st = sel_registerName("getTimestampFrequency");
            unsigned cores = [(id)d respondsToSelector:sc] ? ((unsigned (*)(id, SEL))objc_msgSend)(d, sc) : 0;
            uint64_t vram = [(id)d respondsToSelector:sm] ? ((uint64_t (*)(id, SEL))objc_msgSend)(d, sm) : 0;
            uint64_t hz = [(id)d respondsToSelector:st] ? ((uint64_t (*)(id, SEL))objc_msgSend)(d, st) : 0;
            check(cores > 0, [NSString stringWithFormat:@"SEL-003 gpuCoreCount %u (the card's SMs)", cores]);
            check(vram >= (1ull << 30), [NSString stringWithFormat:@"SEL-003 dedicatedMemorySize %llu", (unsigned long long)vram]);
            check(hz > 0, [NSString stringWithFormat:@"SEL-003 getTimestampFrequency %llu Hz", (unsigned long long)hz]);
            check(d.barycentricCoordsSupported == d.supportsShaderBarycentricCoordinates, @"SEL-003 areBarycentricCoordsSupported = the claim");
        }

        /* C-175: every object-valued property of the device answers */
        unsigned n = 0;
        objc_property_t *pr = protocol_copyPropertyList(@protocol(MTLDevice), &n);
        for (unsigned i = 0; i < n; i++) {
            const char *nm = property_getName(pr[i]), *at = property_getAttributes(pr[i]);
            if (!at || at[1] != '@') continue;   /* objects only */
            SEL s = sel_registerName(nm);
            if (![(id)d respondsToSelector:s]) { check(0, [NSString stringWithFormat:@"C-175 device does not answer %s", nm]); continue; }
            id val = ((id (*)(id, SEL))objc_msgSend)(d, s);
            check(val != nil, [NSString stringWithFormat:@"C-175 device.%s non-nil", nm]);
        }
        free(pr);
        printf("NVGMETAL_REFLECT %s (%d failures)\n", fails ? "FAIL" : "PASS", fails);
        return fails != 0;
    }
}
