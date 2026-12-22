// texatomic (PB7, 8f6c0125): runs texatomic.metal: 4096 threads add 1 to the 16 texels of a 4x4 R32Uint texture held in
// an argument buffer (256 adds per texel). Checks each texel is 256 and that every texel's returned values are 0..255 once.
// build: xcrun metal -c texatomic.metal -o texatomic.air && xcrun metallib texatomic.air -o texatomic.metallib
//        clang -fobjc-arc -O1 -framework Foundation -framework Metal -framework IOKit texatomic.m -o texatomic
// usage: texatomic BUNDLE texatomic.metallib [direct]   prints TEXATOMIC lines and TEXATOMIC PASS|FAIL
// direct: the library's kernel takes the texture as [[texture(0)]] (texatomic_direct.metal), the same check without an argument buffer
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <IOKit/IOKitLib.h>

int main(int argc, char **argv) { @autoreleasepool {
    setvbuf(stdout, NULL, _IOLBF, 0);
    if (argc != 3 && argc != 4) { printf("usage: texatomic BUNDLE LIB\nTEXATOMIC FAIL usage\n"); return 2; }
    NSBundle *bu = [NSBundle bundleWithPath:@(argv[1])]; NSError *e = nil;
    if (![bu loadAndReturnError:&e]) { printf("TEXATOMIC FAIL bundle: %s\n", e.localizedDescription.UTF8String); return 1; }
    io_service_t svc = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching("NVGAccelerator"));
    id<MTLDevice> d = svc ? [[bu.principalClass alloc] performSelector:@selector(initWithAcceleratorPort:) withObject:(__bridge id)(void *)(uintptr_t)svc] : nil;
    if (!d) { printf("TEXATOMIC FAIL no NVGMTLDevice\n"); return 1; }
    NSData *data = [NSData dataWithContentsOfFile:@(argv[2])];
    id<MTLLibrary> lib = data ? [d newLibraryWithData:dispatch_data_create(data.bytes, data.length, NULL, DISPATCH_DATA_DESTRUCTOR_DEFAULT) error:&e] : nil;
    id<MTLFunction> f = [lib newFunctionWithName:@"texatomic"];
    id<MTLComputePipelineState> ps = f ? [d newComputePipelineStateWithFunction:f error:&e] : nil;
    if (!ps) { printf("TEXATOMIC FAIL pipeline: %s\n", e.localizedDescription.UTF8String); return 1; }
    enum { N = 4096, W = 4 };
    MTLTextureDescriptor *td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatR32Uint width:W height:W mipmapped:NO];
    td.usage = MTLTextureUsageShaderRead | MTLTextureUsageShaderWrite;
    if (@available(macOS 14.0, *)) td.usage |= MTLTextureUsageShaderAtomic;
    td.storageMode = MTLStorageModeManaged;
    id<MTLTexture> t = [d newTextureWithDescriptor:td];
    if (!t) { printf("TEXATOMIC FAIL texture (R32Uint with ShaderAtomic refused)\n"); return 1; }
    uint32_t zero[W * W] = {0};
    [t replaceRegion:MTLRegionMake2D(0, 0, W, W) mipmapLevel:0 withBytes:zero bytesPerRow:W * 4];
    const BOOL direct = argc == 4 && !strcmp(argv[3], "direct");
    id<MTLArgumentEncoder> ae = direct ? nil : [f newArgumentEncoderWithBufferIndex:0];
    if (!direct && !ae) { printf("TEXATOMIC FAIL no argument encoder\n"); return 1; }
    id<MTLBuffer> ab = direct ? nil : [d newBufferWithLength:ae.encodedLength options:MTLResourceStorageModeShared];
    if (!direct) { [ae setArgumentBuffer:ab offset:0]; [ae setTexture:t atIndex:0]; }
    id<MTLBuffer> old = [d newBufferWithLength:N * 4 options:MTLResourceStorageModeShared];
    memset(old.contents, 0xff, N * 4);
    id<MTLCommandQueue> q = [d newCommandQueue];
    id<MTLCommandBuffer> cb = [q commandBuffer];
    id<MTLComputeCommandEncoder> ce = [cb computeCommandEncoder];
    [ce setComputePipelineState:ps];
    if (direct) [ce setTexture:t atIndex:0];
    else { [ce setBuffer:ab offset:0 atIndex:0]; [ce useResource:t usage:MTLResourceUsageRead | MTLResourceUsageWrite]; }
    [ce setBuffer:old offset:0 atIndex:1];
    [ce dispatchThreads:MTLSizeMake(N, 1, 1) threadsPerThreadgroup:MTLSizeMake(64, 1, 1)];
    [ce endEncoding];
    id<MTLFunction> rf = [lib newFunctionWithName:@"texread"];
    id<MTLComputePipelineState> rps = rf ? [d newComputePipelineStateWithFunction:rf error:&e] : nil;
    if (!rps) { printf("TEXATOMIC FAIL texread pipeline: %s\n", e.localizedDescription.UTF8String); return 1; }
    id<MTLBuffer> rb = [d newBufferWithLength:W * W * 4 options:MTLResourceStorageModeShared];
    memset(rb.contents, 0xee, W * W * 4);
    id<MTLComputeCommandEncoder> re = [cb computeCommandEncoder];
    [re setComputePipelineState:rps]; [re setTexture:t atIndex:0]; [re setBuffer:rb offset:0 atIndex:0];
    [re dispatchThreads:MTLSizeMake(W * W, 1, 1) threadsPerThreadgroup:MTLSizeMake(W * W, 1, 1)];
    [re endEncoding];
    [cb commit]; [cb waitUntilCompleted];
    if (cb.error) { printf("TEXATOMIC FAIL gpu: %s\n", cb.error.localizedDescription.UTF8String); return 1; }
    uint32_t v[W * W];
    memcpy(v, rb.contents, sizeof v);
    int bad = 0, dup = 0;
    for (int i = 0; i < W * W; i++) if (v[i] != N / (W * W)) bad++;
    const uint32_t *o = old.contents;
    for (int c = 0; c < W * W; c++) {
        uint8_t seen[N / (W * W)] = {0};
        for (int g = c; g < N; g += W * W) { uint32_t x = o[g]; if (x >= N / (W * W) || seen[x]++) dup++; }
    }
    printf("TEXATOMIC old[0..15]"); for (int g = 0; g < 16; g++) printf(" %u", o[g]); printf(" old[16..31]"); for (int g = 16; g < 32; g++) printf(" %u", o[g]);
    printf(" texels"); for (int i = 0; i < W * W; i++) printf(" %u", v[i]); printf("\n");
    printf("TEXATOMIC %s texels %u %u %u %u ... (want %d) bad %d returned-values bad %d\n", direct ? "direct" : "argbuf", v[0], v[1], v[2], v[3], N / (W * W), bad, dup);
    printf("TEXATOMIC %s\n", bad || dup ? "FAIL" : "PASS");
    return bad || dup;
} }
