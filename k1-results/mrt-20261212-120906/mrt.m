#import <Metal/Metal.h>
#import <IOKit/IOKitLib.h>
int main(void){ @autoreleasepool{
  NSBundle*b=[NSBundle bundleWithPath:@(getenv("NVG_MT_BUNDLE"))]; [b load];
  io_service_t sv=IOServiceGetMatchingService(kIOMainPortDefault,IOServiceMatching("NVGAccelerator"));
  id<MTLDevice> d=[[[b principalClass] alloc] performSelector:@selector(initWithAcceleratorPort:) withObject:(__bridge id)(void*)(uintptr_t)sv];
  NSError*e=nil; id<MTLLibrary> l=[d newLibraryWithURL:[NSURL fileURLWithPath:@(getenv("MRT_LIB"))] error:&e];
  if(!l){ printf("no library %s\n",e.description.UTF8String); return 2; }
  id<MTLCommandQueue> q=[d newCommandQueue];
  float pos[]={-1,-1, 1,-1, -1,1, 1,1}; uint16_t idx[]={0,1,2,3};
  id<MTLBuffer> vb=[d newBufferWithBytes:pos length:sizeof pos options:0], ib=[d newBufferWithBytes:idx length:sizeof idx options:0];
  struct C { const char*n; NSString*fs; MTLPixelFormat f1; int w0,w1,mask1,blend; } C[]={
    {"ambas BGRA8+RGBA16F",@"fs_both",MTLPixelFormatRGBA16Float,1,1,1,0},
    {"ambas BGRA8+BGRA8",@"fs_both",MTLPixelFormatBGRA8Unorm,1,1,1,0},
    {"solo color0, 2 adjuntos",@"fs_one",MTLPixelFormatRGBA16Float,1,0,1,0},
    {"solo color1, 2 adjuntos",@"fs_second",MTLPixelFormatRGBA16Float,0,1,1,0},
    {"ambas, mascara color1=0",@"fs_both",MTLPixelFormatRGBA16Float,1,0,0,0},
    {"ambas BGRA8+BGRA8 blend",@"fs_both",MTLPixelFormatBGRA8Unorm,1,1,1,1}};
  int bad=0;
  for(int c=0;c<6;c++){
    MTLRenderPipelineDescriptor*p=[MTLRenderPipelineDescriptor new];
    p.label=@(C[c].n); p.vertexFunction=[l newFunctionWithName:@"vs"]; p.fragmentFunction=[l newFunctionWithName:C[c].fs];
    p.colorAttachments[0].pixelFormat=MTLPixelFormatBGRA8Unorm; p.colorAttachments[1].pixelFormat=C[c].f1;
    if(!C[c].mask1) p.colorAttachments[1].writeMask=MTLColorWriteMaskNone;
    if(C[c].blend) for(int i=0;i<2;i++){ p.colorAttachments[i].blendingEnabled=YES; p.colorAttachments[i].sourceRGBBlendFactor=MTLBlendFactorOne; p.colorAttachments[i].destinationRGBBlendFactor=MTLBlendFactorOneMinusSourceAlpha; p.colorAttachments[i].sourceAlphaBlendFactor=MTLBlendFactorOne; p.colorAttachments[i].destinationAlphaBlendFactor=MTLBlendFactorOneMinusSourceAlpha; }
    id<MTLRenderPipelineState> ps=[d newRenderPipelineStateWithDescriptor:p error:&e];
    if(!ps){ printf("FAIL %s: pipeline: %.300s\n",C[c].n,e.localizedDescription.UTF8String); bad++; continue; }
    MTLRenderPassDescriptor*rp=[MTLRenderPassDescriptor new]; id<MTLTexture> t[2]; id<MTLBuffer> rb[2]; int bpp[2]={4,C[c].f1==MTLPixelFormatRGBA16Float?8:4};
    for(int i=0;i<2;i++){ MTLTextureDescriptor*td=[MTLTextureDescriptor texture2DDescriptorWithPixelFormat:i?C[c].f1:MTLPixelFormatBGRA8Unorm width:64 height:64 mipmapped:NO];
      td.usage=MTLTextureUsageRenderTarget; td.storageMode=MTLStorageModePrivate; t[i]=[d newTextureWithDescriptor:td];
      rb[i]=[d newBufferWithLength:64*64*bpp[i] options:MTLResourceStorageModeShared];
      rp.colorAttachments[i].texture=t[i]; rp.colorAttachments[i].loadAction=MTLLoadActionClear; rp.colorAttachments[i].storeAction=MTLStoreActionStore; rp.colorAttachments[i].clearColor=MTLClearColorMake(0,0,0,0); }
    id<MTLCommandBuffer> cb=[q commandBuffer]; id<MTLRenderCommandEncoder> en=[cb renderCommandEncoderWithDescriptor:rp];
    [en setRenderPipelineState:ps]; [en setVertexBuffer:vb offset:0 atIndex:0];
    [en drawIndexedPrimitives:MTLPrimitiveTypeTriangleStrip indexCount:4 indexType:MTLIndexTypeUInt16 indexBuffer:ib indexBufferOffset:0]; [en endEncoding];
    id<MTLBlitCommandEncoder> bl=[cb blitCommandEncoder];
    for(int i=0;i<2;i++) [bl copyFromTexture:t[i] sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0,0,0) sourceSize:MTLSizeMake(64,64,1) toBuffer:rb[i] destinationOffset:0 destinationBytesPerRow:64*bpp[i] destinationBytesPerImage:64*64*bpp[i]];
    [bl endEncoding]; [cb commit]; [cb waitUntilCompleted];
    uint32_t w8=0xffff00ff; uint16_t h[4]={0x3800,0x3400,0x4000,0x3c00}; uint32_t c8b=0xff8040ff; long wrong[2]={0,0};
    for(int px=0;px<4096;px++){ uint32_t v0=((uint32_t*)rb[0].contents)[px]; if(C[c].w0 && v0!=w8) wrong[0]++;
      if(C[c].w1){ if(bpp[1]==8){ if(memcmp((char*)rb[1].contents+px*8,h,8)) wrong[1]++; } else { uint32_t v=((uint32_t*)rb[1].contents)[px]; uint8_t*u=(uint8_t*)&v; if(!(u[2]>=127&&u[2]<=128&&u[1]>=63&&u[1]<=64&&u[0]==255&&u[3]==255)) wrong[1]++; } } }
    int ok=cb.status==MTLCommandBufferStatusCompleted && !wrong[0] && !wrong[1]; bad+=!ok; (void)c8b;
    printf("%s %s: status %ld, mal color0 %ld, color1 %ld (px0 %08x / %08x)\n",ok?"PASS":"FAIL",C[c].n,(long)cb.status,wrong[0],wrong[1],*(uint32_t*)rb[0].contents,*(uint32_t*)rb[1].contents);
  }
  return bad?1:0;
}}
