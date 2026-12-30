/* H3: MetalFX's reactive mask reaches DLSS (BiasCurrentColorMask) and the scaler still runs. A static fine pattern is
 * sampled with a jittered camera for 32 frames, with the mask at 0 and at 1; both runs must complete and near the true
 * picture (supersampled per output pixel). Whether the model honours the mask is only printed: DLSS's transformer models
 * ignore that hint by NVIDIA's design (DLSS Programming Guide 3.15; measured 22-dic, DLSS 310.9.16: equal errors).
 * clang -fobjc-arc -framework Metal -framework MetalFX -framework Foundation -framework IOKit nvgmetal_mfx.m
 * run: NVGMETAL_MFX_PROBE=1 ./nvgmetal_mfx NVGMetal.bundle   (the bundle as in nvgmetal_rt) */
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <MetalFX/MetalFX.h>
#import <IOKit/IOKitLib.h>

enum { IW = 960, IH = 540, OW = 1920, OH = 1080, FRAMES = 32 };

static uint16_t half(float f) { union { float f; uint32_t u; } x = { f }; if (f == 0) return 0;
    return (uint16_t)(((x.u >> 16) & 0x8000) | ((((x.u >> 23) & 0xff) - 112) << 10) | ((x.u >> 13) & 0x3ff)); }
static float unhalf(uint16_t h) { int e = (h >> 10) & 31; float m = (h & 1023) / 1024.0f;
    float v = e ? ldexpf(1 + m, e - 15) : ldexpf(m, -14); return h & 0x8000 ? -v : v; }

static id<MTLTexture> tex(id<MTLDevice> d, MTLPixelFormat f, int w, int h, MTLTextureUsage u)
{
    MTLTextureDescriptor *td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:f width:w height:h mipmapped:NO];
    td.storageMode = MTLStorageModePrivate; td.usage = u;
    return [d newTextureWithDescriptor:td];
}
static void upload(id<MTLBlitCommandEncoder> b, id<MTLBuffer> from, id<MTLTexture> to, int bpp)
{
    [b copyFromBuffer:from sourceOffset:0 sourceBytesPerRow:to.width * bpp sourceBytesPerImage:to.width * to.height * bpp
           sourceSize:MTLSizeMake(to.width, to.height, 1) toTexture:to destinationSlice:0 destinationLevel:0
    destinationOrigin:MTLOriginMake(0, 0, 0)];
}

/* rings of growing frequency, in input pixel units */
static float pattern(float x, float y)
{
    const float dx = x - IW / 2.0f, dy = y - IH / 2.0f;
    return 0.5f + 0.4f * sinf((dx * dx + dy * dy) * 0.004f);
}
static float halton(int i, int base) { float f = 1, r = 0; for (; i > 0; i /= base) { f /= base; r += f * (i % base); } return r; }

/* mean absolute error of the last output against the supersampled pattern, in the middle of the picture; < 0 = failed */
static int noreact;   /* "noreact": a plain temporal scaler, to tell a DLSS failure from a mask one */
static float error_of(id<MTLDevice> dev, id<MTLCommandQueue> q, float mask)
{
    MTLFXTemporalScalerDescriptor *d = [MTLFXTemporalScalerDescriptor new];
    d.inputWidth = IW; d.inputHeight = IH; d.outputWidth = OW; d.outputHeight = OH;
    d.colorTextureFormat = MTLPixelFormatRGBA16Float; d.depthTextureFormat = MTLPixelFormatDepth32Float;
    d.motionTextureFormat = MTLPixelFormatRG16Float; d.outputTextureFormat = MTLPixelFormatRGBA16Float;
    d.reactiveMaskTextureEnabled = !noreact; d.reactiveMaskTextureFormat = MTLPixelFormatR8Unorm;
    id<MTLFXTemporalScaler> s = [d newTemporalScalerWithDevice:dev];
    if (!s) { printf("no scaler\n"); return -1; }
    if (![NSStringFromClass([(id)s class]) hasPrefix:@"NVG"]) {
        printf("scaler is %s, not the DLSS one\n", NSStringFromClass([(id)s class]).UTF8String); return -1; }
    id<MTLTexture> color = tex(dev, d.colorTextureFormat, IW, IH, s.colorTextureUsage | MTLTextureUsageShaderRead);
    id<MTLTexture> depth = tex(dev, d.depthTextureFormat, IW, IH, s.depthTextureUsage | MTLTextureUsageShaderRead);
    id<MTLTexture> motion = tex(dev, d.motionTextureFormat, IW, IH, s.motionTextureUsage | MTLTextureUsageShaderRead);
    id<MTLTexture> react = tex(dev, d.reactiveMaskTextureFormat, IW, IH, s.reactiveTextureUsage | MTLTextureUsageShaderRead);
    id<MTLTexture> out = tex(dev, d.outputTextureFormat, OW, OH, s.outputTextureUsage);
    id<MTLBuffer> cbuf = [dev newBufferWithLength:IW * IH * 8 options:0], zbuf = [dev newBufferWithLength:IW * IH * 4 options:0];
    id<MTLBuffer> mbuf = [dev newBufferWithLength:IW * IH * 4 options:0], rbuf = [dev newBufferWithLength:IW * IH options:0];
    id<MTLBuffer> back = [dev newBufferWithLength:OW * OH * 8 options:0];
    memset(mbuf.contents, 0, mbuf.length); memset(rbuf.contents, (int)(mask * 255), rbuf.length);
    for (int f = 0; f < FRAMES; f++) {
        uint16_t *c = cbuf.contents; float *z = zbuf.contents;
        /* MetalFX's jitterOffset is minus the sample's offset from the pixel centre */
        const float jx = halton(f + 1, 2) - 0.5f, jy = halton(f + 1, 3) - 0.5f;
        for (int y = 0; y < IH; y++)
            for (int x = 0; x < IW; x++) {
                const uint16_t v = half(pattern(x + 0.5f - jx, y + 0.5f - jy));
                uint16_t *p = c + (y * IW + x) * 4; p[0] = p[1] = p[2] = v; p[3] = half(1);
                z[y * IW + x] = 0.5f;
            }
        id<MTLCommandBuffer> cb = [q commandBuffer];
        id<MTLBlitCommandEncoder> b = [cb blitCommandEncoder];
        upload(b, cbuf, color, 8); upload(b, zbuf, depth, 4); upload(b, mbuf, motion, 4); upload(b, rbuf, react, 1);
        [b endEncoding];
        s.colorTexture = color; s.depthTexture = depth; s.motionTexture = motion; s.outputTexture = out;
        s.reactiveMaskTexture = noreact ? nil : react; s.motionVectorScaleX = 1; s.motionVectorScaleY = 1;
        s.jitterOffsetX = jx; s.jitterOffsetY = jy; s.depthReversed = NO; s.reset = f == 0;
        s.inputContentWidth = IW; s.inputContentHeight = IH;
        [s encodeToCommandBuffer:cb];
        b = [cb blitCommandEncoder];
        [b copyFromTexture:out sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0, 0, 0) sourceSize:MTLSizeMake(OW, OH, 1)
                  toBuffer:back destinationOffset:0 destinationBytesPerRow:OW * 8 destinationBytesPerImage:OW * OH * 8];
        [b endEncoding];
        [cb commit]; [cb waitUntilCompleted];
        if (cb.status != MTLCommandBufferStatusCompleted) { printf("frame %d: %s\n", f, cb.error.description.UTF8String); return -1; }
    }
    const uint16_t *o = back.contents;
    double err = 0; int n = 0;
    for (int y = OH / 4; y < OH * 3 / 4; y++)
        for (int x = OW / 4; x < OW * 3 / 4; x++, n++) {
            float want = 0;
            for (int k = 0; k < 16; k++) want += pattern((x + (k % 4 + 0.5f) / 4) / 2, (y + (k / 4 + 0.5f) / 4) / 2);
            err += fabsf(unhalf(o[(y * OW + x) * 4]) - want / 16);
        }
    printf("mask %.0f: error %.4f\n", mask, err / n);
    return (float)(err / n);
}

int main(int argc, char **argv)
{
    @autoreleasepool {
        if (argc < 2) { printf("usage: nvgmetal_mfx NVGMetal.bundle\n"); return 2; }
        NSBundle *bundle = [NSBundle bundleWithPath:@(argv[1])];
        NSError *err = nil;
        if (![bundle loadAndReturnError:&err]) { printf("bundle: %s\n", err.description.UTF8String); return 2; }
        io_service_t svc = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching("NVGAccelerator"));
        if (!svc) { printf("no NVGAccelerator service\n"); return 2; }
        id<MTLDevice> dev = [[bundle.principalClass alloc] performSelector:@selector(initWithAcceleratorPort:)
                                                                withObject:(__bridge id)(void *)(uintptr_t)svc];
        IOObjectRelease(svc);
        if (!dev) { printf("no device\n"); return 2; }
        id<MTLCommandQueue> q = [dev newCommandQueue];
        if (argc > 2 && !strcmp(argv[2], "noreact")) { noreact = 1; const float t = error_of(dev, q, 0);
            printf("NVGMETAL_MFX SR %s\n", t >= 0 && t < 0.2f ? "PASS" : "FAIL"); return !(t >= 0 && t < 0.2f); }
        const float off = error_of(dev, q, 0), on = error_of(dev, q, 1);
        const int ok = off >= 0 && off < 0.2f && on >= 0 && on < 0.2f;
        if (ok) printf("the model %s the reactive mask\n", off < 0.8f * on ? "honours" : "ignores");
        printf("NVGMETAL_MFX H3 %s\n", ok ? "PASS" : "FAIL");
        return !ok;
    }
}
