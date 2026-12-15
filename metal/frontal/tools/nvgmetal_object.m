/* nvgmetal_object: one M11 object-function variant per process (K1 bisection of the ronda 32-34 hang, Xid 109, in
 * nvgmetal_render's mesh-object). usage: nvgmetal_object NVGMetal.bundle nvgmetal_object.metallib VARIANT
 *   const    object without resources (control)                 want left ff996633, right ff0099cc
 *   shared   col[tg] from a shared [[buffer(0)]]                 same
 *   private  the same from a private buffer (blit)               same
 *   bytes    the same through setObjectBytes                     same
 *   idx0     col[0] in both threadgroups                         both ff996633
 *   nogrid   reads col[tg], launches no mesh threadgroup         both 00000000 (the clear)
 *   cbuf     col[tg] from a constant-address-space buffer        left ff996633, right ff0099cc
 * Prints NVGMETAL_OBJECT PASS|FAIL <variant>; a command buffer not done in 20 s: FAIL ... hang, exit 3. */
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <IOKit/IOKitLib.h>
#include <unistd.h>

int main(int argc, char **argv)
{
    setvbuf(stdout, NULL, _IOLBF, 0);
    @autoreleasepool {
        if (argc < 4) { fprintf(stderr, "usage: %s NVGMetal.bundle nvgmetal_object.metallib VARIANT\n", argv[0]); return 2; }
        NSString *var = @(argv[3]);
        NSBundle *bundle = [NSBundle bundleWithPath:@(argv[1])];
        NSError *err = nil;
        if (!bundle || ![bundle loadAndReturnError:&err]) { printf("NVGMETAL_OBJECT FAIL %s bundle: %s\n", argv[3], err.localizedDescription.UTF8String); return 1; }
        io_service_t svc = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching("NVGAccelerator"));
        if (!svc) { printf("NVGMETAL_OBJECT FAIL %s no NVGAccelerator\n", argv[3]); return 1; }
        id<MTLDevice> d = [[bundle.principalClass alloc] performSelector:@selector(initWithAcceleratorPort:) withObject:(__bridge id)(void *)(uintptr_t)svc];
        IOObjectRelease(svc);
        if (!d) { printf("NVGMETAL_OBJECT FAIL %s device refused\n", argv[3]); return 1; }
        id<MTLLibrary> lib = [d newLibraryWithURL:[NSURL fileURLWithPath:@(argv[2])] error:&err];
        if (!lib) { printf("NVGMETAL_OBJECT FAIL %s library: %s\n", argv[3], err.localizedDescription.UTF8String); return 1; }
        NSString *fn = [var isEqualToString:@"const"] ? @"ob_const" : [var isEqualToString:@"idx0"] ? @"ob_idx0"
                     : [var isEqualToString:@"nogrid"] ? @"ob_nogrid" : [var isEqualToString:@"cbuf"] ? @"ob_cbuf" : @"ob_buf";
        MTLMeshRenderPipelineDescriptor *md = [MTLMeshRenderPipelineDescriptor new];
        md.objectFunction = [lib newFunctionWithName:fn];
        md.meshFunction = [lib newFunctionWithName:@"ob_mesh"]; md.fragmentFunction = [lib newFunctionWithName:@"ob_fragment"];
        md.colorAttachments[0].pixelFormat = MTLPixelFormatRGBA8Unorm;
        id<MTLRenderPipelineState> op = [d newRenderPipelineStateWithMeshDescriptor:md options:MTLPipelineOptionNone reflection:nil error:&err];
        printf("pipeline %s %s\n", fn.UTF8String, op ? "ok" : err.localizedDescription.UTF8String);
        if (!op) { printf("NVGMETAL_OBJECT FAIL %s pipeline\n", argv[3]); return 1; }
        id<MTLCommandQueue> q = [d newCommandQueue];
        const float cols[8] = { 0.2f, 0.4f, 0.6f, 1, 0.8f, 0.6f, 0.0f, 1 };
        id<MTLBuffer> cb0 = [d newBufferWithBytes:cols length:sizeof cols options:MTLResourceStorageModeShared];
        if ([var isEqualToString:@"private"]) {
            id<MTLBuffer> p = [d newBufferWithLength:sizeof cols options:MTLResourceStorageModePrivate];
            id<MTLCommandBuffer> b = [q commandBuffer];
            id<MTLBlitCommandEncoder> be = [b blitCommandEncoder];
            [be copyFromBuffer:cb0 sourceOffset:0 toBuffer:p destinationOffset:0 size:sizeof cols];
            [be endEncoding]; [b commit]; [b waitUntilCompleted];
            cb0 = p;
        }
        MTLTextureDescriptor *td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm width:64 height:64 mipmapped:NO];
        td.usage = MTLTextureUsageRenderTarget; td.storageMode = MTLStorageModePrivate;
        id<MTLTexture> rt = [d newTextureWithDescriptor:td];
        MTLRenderPassDescriptor *rp = [MTLRenderPassDescriptor renderPassDescriptor];
        rp.colorAttachments[0].texture = rt; rp.colorAttachments[0].loadAction = MTLLoadActionClear;
        rp.colorAttachments[0].clearColor = MTLClearColorMake(0, 0, 0, 0); rp.colorAttachments[0].storeAction = MTLStoreActionStore;
        id<MTLBuffer> rb = [d newBufferWithLength:64 * 64 * 4 options:MTLResourceStorageModeShared];
        memset(rb.contents, 0xee, 64 * 64 * 4);
        id<MTLCommandBuffer> cb = [q commandBuffer];
        id<MTLRenderCommandEncoder> e = [cb renderCommandEncoderWithDescriptor:rp];
        [e setRenderPipelineState:op];
        if ([var isEqualToString:@"bytes"]) [e setObjectBytes:cols length:sizeof cols atIndex:0];
        else if (![var isEqualToString:@"const"]) [e setObjectBuffer:cb0 offset:0 atIndex:0];
        [e drawMeshThreadgroups:MTLSizeMake(2, 1, 1) threadsPerObjectThreadgroup:MTLSizeMake(4, 1, 1) threadsPerMeshThreadgroup:MTLSizeMake(8, 1, 1)];
        [e endEncoding];
        id<MTLBlitCommandEncoder> be = [cb blitCommandEncoder];
        [be copyFromTexture:rt sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0, 0, 0) sourceSize:MTLSizeMake(64, 64, 1)
                   toBuffer:rb destinationOffset:0 destinationBytesPerRow:256 destinationBytesPerImage:64 * 256];
        [be endEncoding];
        dispatch_semaphore_t done = dispatch_semaphore_create(0);
        [cb addCompletedHandler:^(id<MTLCommandBuffer> b) { (void)b; dispatch_semaphore_signal(done); }];
        [cb commit];
        if (dispatch_semaphore_wait(done, dispatch_time(DISPATCH_TIME_NOW, 20 * NSEC_PER_SEC))) {
            printf("NVGMETAL_OBJECT FAIL %s hang (command buffer not done after 20 s, status %ld)\n", argv[3], (long)cb.status);
            fflush(stdout); _exit(3);
        }
        if (cb.status != MTLCommandBufferStatusCompleted) {
            printf("NVGMETAL_OBJECT FAIL %s status %ld %s\n", argv[3], (long)cb.status, cb.error ? cb.error.localizedDescription.UTF8String : "");
            return 1;
        }
        const uint32_t *px = rb.contents;
        uint32_t wl = 0xff996633u, wr = 0xff0099ccu;
        if ([var isEqualToString:@"idx0"]) wr = wl;
        if ([var isEqualToString:@"nogrid"]) wl = wr = 0;
        unsigned bad = 0;
        for (int y = 0; y < 64; y++)
            for (int x = 0; x < 64; x++) {
                const uint32_t v = px[y * 64 + x], w = x < 32 ? wl : wr;
                for (int k = 0; k < 32; k += 8) bad += abs((int)((v >> k) & 0xff) - (int)((w >> k) & 0xff)) > 1;
            }
        printf("%s: left 0x%08x (want %08x), right 0x%08x (want %08x); %u wrong\n", argv[3], px[32 * 64 + 8], wl, px[32 * 64 + 56], wr, bad);
        printf("NVGMETAL_OBJECT %s %s\n", bad ? "FAIL" : "PASS", argv[3]);
        return bad ? 1 : 0;
    }
}
