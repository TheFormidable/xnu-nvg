// carga_sparse: 600 MTLTexture privadas 256x256 BGRA8 vivas a la vez, clear de cada una por render pass (color por índice),
// y blit de un texel de 10 de ellas (incluidas 300 y 599) a un buffer compartido. Comprueba la tabla de binds sparse (cc27494).
// usage: carga_sparse NVGMetal.bundle [--iosurface] [N] [service]
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <IOKit/IOKitLib.h>
#import <IOSurface/IOSurface.h>
static void col(unsigned i, uint8_t c[4]);
// --iosurface N: N IOSurfaces BGRA8 128x128, each wrapped by newTextureWithDescriptor:iosurface:plane:0 (the WindowServer path:
// surface import + sparse bind), all kept alive, cleared with a colour per index, texel (64,64) of 10 read with IOSurfaceLock
static int run_iosurface(id<MTLDevice> d, unsigned N) {
    id<MTLCommandQueue> q = [d newCommandQueue];
    MTLTextureDescriptor *td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm width:128 height:128 mipmapped:NO];
    td.storageMode = MTLStorageModeManaged; td.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
    NSDictionary *props = @{(id)kIOSurfaceWidth: @128, (id)kIOSurfaceHeight: @128, (id)kIOSurfaceBytesPerElement: @4,
                            (id)kIOSurfaceBytesPerRow: @(128 * 4), (id)kIOSurfacePixelFormat: @((unsigned)'BGRA')};
    NSMutableArray *surf = [NSMutableArray array]; NSMutableArray<id<MTLTexture>> *tex = [NSMutableArray array];
    for (unsigned i = 0; i < N; i++) {
        IOSurfaceRef s = IOSurfaceCreate((__bridge CFDictionaryRef)props);
        if (!s) { printf("CARGA_SPARSE FAIL IOSurface %u of %u is NULL\n", i, N); return 1; }
        [surf addObject:(__bridge_transfer id)s];
        id<MTLTexture> t = [d newTextureWithDescriptor:td iosurface:s plane:0];
        if (!t) { printf("CARGA_SPARSE FAIL iosurface texture %u of %u is nil\n", i, N); return 1; }
        [tex addObject:t];
    }
    printf("created %u iosurface textures\n", N);
    id<MTLCommandBuffer> cb = [q commandBuffer];
    for (unsigned i = 0; i < N; i++) {
        uint8_t c[4]; col(i, c);
        MTLRenderPassDescriptor *rp = [MTLRenderPassDescriptor renderPassDescriptor];
        rp.colorAttachments[0].texture = tex[i]; rp.colorAttachments[0].loadAction = MTLLoadActionClear;
        rp.colorAttachments[0].storeAction = MTLStoreActionStore;
        rp.colorAttachments[0].clearColor = MTLClearColorMake(c[0] / 255.0, c[1] / 255.0, c[2] / 255.0, 1.0);
        [[cb renderCommandEncoderWithDescriptor:rp] endEncoding];
    }
    double t0 = CFAbsoluteTimeGetCurrent();
    [cb commit]; [cb waitUntilCompleted];
    printf("command buffer status %ld %.1f ms%s%s\n", (long)cb.status, (CFAbsoluteTimeGetCurrent() - t0) * 1e3,
           cb.error ? " error " : "", cb.error ? cb.error.localizedDescription.UTF8String : "");
    unsigned pick[10] = {0, 1, 255, 256, 257, 300, 400, 500, 598, 599}, np = 0, bad = 0;
    for (unsigned k = 0; k < 10; k++) if (pick[k] < N) pick[np++] = pick[k];
    for (unsigned k = 0; k < np; k++) {
        IOSurfaceRef s = (__bridge IOSurfaceRef)surf[pick[k]]; uint8_t c[4]; col(pick[k], c);
        IOSurfaceLock(s, kIOSurfaceLockReadOnly, NULL);
        const uint8_t *p = (const uint8_t *)IOSurfaceGetBaseAddress(s) + 64 * IOSurfaceGetBytesPerRow(s) + 64 * 4;
        int ok = p[0] == c[2] && p[1] == c[1] && p[2] == c[0] && p[3] == 255;
        printf("surface %3u: %02x%02x%02x%02x want %02x%02x%02x%02x %s\n", pick[k], p[0], p[1], p[2], p[3], c[2], c[1], c[0], 255, ok ? "ok" : "WRONG");
        IOSurfaceUnlock(s, kIOSurfaceLockReadOnly, NULL);
        bad += !ok;
    }
    int pass = cb.status == MTLCommandBufferStatusCompleted && !bad;
    printf("CARGA_SPARSE %s %u iosurface textures, %u/%u texels ok\n", pass ? "PASS" : "FAIL", N, np - bad, np);
    return pass ? 0 : 1;
}
static void col(unsigned i, uint8_t c[4]);
static void col(unsigned i, uint8_t c[4]) { c[0] = i & 255; c[1] = (i >> 8) * 60 + 30; c[2] = (i * 7 + 11) & 255; c[3] = 255; } // R G B A
int main(int argc, char **argv) {
    setvbuf(stdout, NULL, _IOLBF, 0);
    @autoreleasepool {
        if (argc < 2) { fprintf(stderr, "usage: %s NVGMetal.bundle [N] [service]\n", argv[0]); return 2; }
        int ios = argc > 2 && !strcmp(argv[2], "--iosurface"); int a = ios ? 3 : 2;
        unsigned N = argc > a ? (unsigned)atoi(argv[a]) : 600;
        const char *svc_name = argc > a + 1 ? argv[a + 1] : "NVGAccelerator";
        NSBundle *bundle = [NSBundle bundleWithPath:@(argv[1])]; NSError *err = nil;
        if (!bundle || ![bundle loadAndReturnError:&err]) { printf("CARGA_SPARSE FAIL bundle: %s\n", err.localizedDescription.UTF8String); return 1; }
        Class cls = bundle.principalClass;
        io_service_t svc = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching(svc_name));
        if (!svc) { printf("CARGA_SPARSE FAIL no %s service\n", svc_name); return 1; }
        id<MTLDevice> d = [[cls alloc] performSelector:@selector(initWithAcceleratorPort:) withObject:(__bridge id)(void *)(uintptr_t)svc];
        IOObjectRelease(svc);
        if (!d) { printf("CARGA_SPARSE FAIL device refused\n"); return 1; }
        printf("device %s\n", d.name.UTF8String);
        if (ios) return run_iosurface(d, N);
        id<MTLCommandQueue> q = [d newCommandQueue];
        MTLTextureDescriptor *td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm width:256 height:256 mipmapped:NO];
        td.storageMode = MTLStorageModePrivate; td.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
        NSMutableArray<id<MTLTexture>> *tex = [NSMutableArray array];
        for (unsigned i = 0; i < N; i++) {
            id<MTLTexture> t = [d newTextureWithDescriptor:td];
            if (!t) { printf("CARGA_SPARSE FAIL texture %u of %u is nil\n", i, N); return 1; }
            [tex addObject:t];
        }
        printf("created %u textures\n", N);
        id<MTLCommandBuffer> cb = [q commandBuffer];
        for (unsigned i = 0; i < N; i++) {
            uint8_t c[4]; col(i, c);
            MTLRenderPassDescriptor *rp = [MTLRenderPassDescriptor renderPassDescriptor];
            rp.colorAttachments[0].texture = tex[i]; rp.colorAttachments[0].loadAction = MTLLoadActionClear;
            rp.colorAttachments[0].storeAction = MTLStoreActionStore;
            rp.colorAttachments[0].clearColor = MTLClearColorMake(c[0] / 255.0, c[1] / 255.0, c[2] / 255.0, 1.0);
            [[cb renderCommandEncoderWithDescriptor:rp] endEncoding];
        }
        unsigned pick[10] = {0, 1, 64, 255, 256, 257, 300, 450, 598, 599}, np = 0;
        for (unsigned k = 0; k < 10; k++) if (pick[k] < N) pick[np++] = pick[k];
        id<MTLBuffer> buf = [d newBufferWithLength:4096 options:MTLResourceStorageModeShared];
        memset(buf.contents, 0, 4096);
        id<MTLBlitCommandEncoder> bl = [cb blitCommandEncoder];
        for (unsigned k = 0; k < np; k++)
            [bl copyFromTexture:tex[pick[k]] sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(128, 128, 0) sourceSize:MTLSizeMake(1, 1, 1)
                       toBuffer:buf destinationOffset:k * 256 destinationBytesPerRow:256 destinationBytesPerImage:256];
        [bl endEncoding];
        double t0 = CFAbsoluteTimeGetCurrent();
        [cb commit]; [cb waitUntilCompleted];
        printf("command buffer status %ld %.1f ms%s%s\n", (long)cb.status, (CFAbsoluteTimeGetCurrent() - t0) * 1e3,
               cb.error ? " error " : "", cb.error ? cb.error.localizedDescription.UTF8String : "");
        unsigned bad = 0;
        for (unsigned k = 0; k < np; k++) {
            const uint8_t *p = (const uint8_t *)buf.contents + k * 256; uint8_t c[4]; col(pick[k], c);
            int ok = p[0] == c[2] && p[1] == c[1] && p[2] == c[0] && p[3] == 255;   // BGRA in memory
            printf("texture %3u: %02x%02x%02x%02x want %02x%02x%02x%02x %s\n", pick[k], p[0], p[1], p[2], p[3], c[2], c[1], c[0], 255, ok ? "ok" : "WRONG");
            bad += !ok;
        }
        int pass = cb.status == MTLCommandBufferStatusCompleted && !bad;
        printf("CARGA_SPARSE %s %u textures, %u/%u texels ok\n", pass ? "PASS" : "FAIL", N, np - bad, np);
        return pass ? 0 : 1;
    }
}
