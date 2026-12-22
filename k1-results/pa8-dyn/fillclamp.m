// PA8 probe: setTriangleFillMode (Fill/Lines) x setDepthClipMode (Clip/Clamp) on one pipeline, one triangle,
// loaded from NVGMetal.bundle by path (argv[1], like metal/frontal/tools/nvgmetal_render.m) with fillclamp.metallib (argv[2]);
// counts the covered pixels of each case; depth z=0.5 for the fill cases, z=1.5 (outside [0,1]) for the clamp cases.
#import <Metal/Metal.h>
#import <IOKit/IOKitLib.h>
#include <stdio.h>
int main(int argc, char **argv) {
  setvbuf(stdout, NULL, _IOLBF, 0);
  @autoreleasepool {
    if (argc < 3) { fprintf(stderr, "usage: %s NVGMetal.bundle fillclamp.metallib\n", argv[0]); return 2; }
    NSError *e = nil; NSBundle *bu = [NSBundle bundleWithPath:@(argv[1])];
    if (!bu || ![bu loadAndReturnError:&e]) { printf("FILLCLAMP FAIL bundle %s\n", e.localizedDescription.UTF8String); return 2; }
    io_service_t svc = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching("NVGAccelerator"));
    if (!svc) { printf("FILLCLAMP FAIL no NVGAccelerator\n"); return 2; }
    id<MTLDevice> d = [[bu.principalClass alloc] performSelector:@selector(initWithAcceleratorPort:) withObject:(__bridge id)(void *)(uintptr_t)svc];
    IOObjectRelease(svc); if (!d) { printf("FILLCLAMP FAIL NVGMTLDevice refused\n"); return 2; }
    id<MTLLibrary> lib = [d newLibraryWithURL:[NSURL fileURLWithPath:@(argv[2])] error:&e];
    if (!lib) { printf("FILLCLAMP FAIL library %s\n", e.description.UTF8String); return 2; }
    MTLRenderPipelineDescriptor *pd = [MTLRenderPipelineDescriptor new];
    pd.vertexFunction = [lib newFunctionWithName:@"vs"]; pd.fragmentFunction = [lib newFunctionWithName:@"fs"];
    pd.colorAttachments[0].pixelFormat = MTLPixelFormatRGBA8Unorm; pd.depthAttachmentPixelFormat = MTLPixelFormatDepth32Float;
    id<MTLRenderPipelineState> ps = [d newRenderPipelineStateWithDescriptor:pd error:&e];
    if (!ps) { printf("FILLCLAMP FAIL pipeline %s\n", e.description.UTF8String); return 2; }
    MTLDepthStencilDescriptor *dd = [MTLDepthStencilDescriptor new]; dd.depthCompareFunction = MTLCompareFunctionAlways; dd.depthWriteEnabled = YES;
    id<MTLDepthStencilState> ds = [d newDepthStencilStateWithDescriptor:dd];
    id<MTLCommandQueue> q = [d newCommandQueue]; const int W = 64;
    MTLTextureDescriptor *td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm width:W height:W mipmapped:NO];
    td.usage = MTLTextureUsageRenderTarget; td.storageMode = MTLStorageModeManaged;
    MTLTextureDescriptor *zd = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatDepth32Float width:W height:W mipmapped:NO];
    zd.usage = MTLTextureUsageRenderTarget; zd.storageMode = MTLStorageModePrivate;
    const char *names[4] = { "fill+clip z0.5", "lines+clip z0.5", "fill+clip z1.5", "fill+clamp z1.5" };
    MTLTriangleFillMode fm[4] = { MTLTriangleFillModeFill, MTLTriangleFillModeLines, MTLTriangleFillModeFill, MTLTriangleFillModeFill };
    MTLDepthClipMode cm[4] = { MTLDepthClipModeClip, MTLDepthClipModeClip, MTLDepthClipModeClip, MTLDepthClipModeClamp };
    float zs[4] = { 0.5f, 0.5f, 1.5f, 1.5f }; int n[4];
    id<MTLCommandBuffer> cb = [q commandBuffer]; id<MTLTexture> t[4];
    for (int c = 0; c < 4; c++) {   // one command buffer, the states change between passes as dynamic state
      t[c] = [d newTextureWithDescriptor:td]; id<MTLTexture> z = [d newTextureWithDescriptor:zd];
      MTLRenderPassDescriptor *rp = [MTLRenderPassDescriptor renderPassDescriptor];
      rp.colorAttachments[0].texture = t[c]; rp.colorAttachments[0].loadAction = MTLLoadActionClear; rp.colorAttachments[0].clearColor = MTLClearColorMake(0,0,0,0);
      rp.colorAttachments[0].storeAction = MTLStoreActionStore;
      rp.depthAttachment.texture = z; rp.depthAttachment.loadAction = MTLLoadActionClear; rp.depthAttachment.clearDepth = 1; rp.depthAttachment.storeAction = MTLStoreActionDontCare;
      id<MTLRenderCommandEncoder> en = [cb renderCommandEncoderWithDescriptor:rp];
      [en setRenderPipelineState:ps]; [en setDepthStencilState:ds]; [en setTriangleFillMode:fm[c]]; [en setDepthClipMode:cm[c]];
      [en setVertexBytes:&zs[c] length:4 atIndex:0]; [en drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3]; [en endEncoding];
      id<MTLBlitCommandEncoder> b = [cb blitCommandEncoder]; [b synchronizeResource:t[c]]; [b endEncoding];
    }
    [cb commit]; [cb waitUntilCompleted];
    if (cb.status != MTLCommandBufferStatusCompleted) { printf("FILLCLAMP FAIL cb status %ld %s\n", (long)cb.status, cb.error.description.UTF8String); return 1; }
    static uint32_t px[64*64];
    for (int c = 0; c < 4; c++) {
      [t[c] getBytes:px bytesPerRow:W*4 fromRegion:MTLRegionMake2D(0,0,W,W) mipmapLevel:0]; n[c] = 0;
      for (int i = 0; i < W*W; i++) n[c] += (px[i] & 0xff) > 0x80;
      printf("FILLCLAMP case %-16s pixels %d\n", names[c], n[c]);
    }
    int ok = n[0] > 800 && n[1] > 0 && n[1] < n[0] / 2 && n[2] == 0 && n[3] == n[0];
    printf("FILLCLAMP %s fill %d lines %d clip-out %d clamp %d\n", ok ? "PASS" : "FAIL", n[0], n[1], n[2], n[3]);
    return ok ? 0 : 1;
  }
}
