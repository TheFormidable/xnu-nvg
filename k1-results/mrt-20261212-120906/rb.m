#import <Metal/Metal.h>
#import <IOKit/IOKitLib.h>
int main(int argc,char**argv){ @autoreleasepool{
  NSBundle*b=[NSBundle bundleWithPath:@(getenv("NVG_MT_BUNDLE"))]; [b load];
  io_service_t sv=IOServiceGetMatchingService(kIOMainPortDefault,IOServiceMatching("NVGAccelerator"));
  id<MTLDevice> d=[[[b principalClass] alloc] performSelector:@selector(initWithAcceleratorPort:) withObject:(__bridge id)(void*)(uintptr_t)sv];
  NSError*e=nil; id<MTLLibrary> l=[d newLibraryWithURL:[NSURL fileURLWithPath:@"/System/Library/PrivateFrameworks/RenderBox.framework/Resources/default.metallib"] error:&e];
  if(!l){ printf("no library %s\n",e.description.UTF8String); return 2; }
  id<MTLCommandQueue> q=[d newCommandQueue];
  MTLPixelFormat F1[]={MTLPixelFormatBGRA8Unorm,MTLPixelFormatRGBA16Float,MTLPixelFormatR8Unorm,MTLPixelFormatR16Float,MTLPixelFormatRG16Float};
  for(int k=0;k<5;k++){
    MTLRenderPipelineDescriptor*p=[MTLRenderPipelineDescriptor new];
    p.label=[NSString stringWithFormat:@"rb%d",k];
    p.vertexFunction=[l newFunctionWithName:@"path_exterior_vertex"]; p.fragmentFunction=[l newFunctionWithName:@"path_exterior_fragment"];
    if(!p.vertexFunction||!p.fragmentFunction){ printf("functions nil v=%d f=%d\n",p.vertexFunction!=nil,p.fragmentFunction!=nil); return 2; }
    p.colorAttachments[0].pixelFormat=MTLPixelFormatBGRA8Unorm; p.colorAttachments[1].pixelFormat=F1[k]; p.stencilAttachmentPixelFormat=MTLPixelFormatStencil8;
    id<MTLRenderPipelineState> ps=[d newRenderPipelineStateWithDescriptor:p error:&e];
    printf("color1=%lu: %s %.200s\n",(unsigned long)F1[k],ps?"pipeline ok":"pipeline NIL",ps?"":e.localizedDescription.UTF8String);
    if(!ps || argc<2) continue;
    MTLRenderPassDescriptor*rp=[MTLRenderPassDescriptor new];
    for(int i=0;i<2;i++){ MTLTextureDescriptor*td=[MTLTextureDescriptor texture2DDescriptorWithPixelFormat:p.colorAttachments[i].pixelFormat width:64 height:64 mipmapped:NO]; td.usage=MTLTextureUsageRenderTarget; td.storageMode=MTLStorageModePrivate; rp.colorAttachments[i].texture=[d newTextureWithDescriptor:td]; }
    MTLTextureDescriptor*sd=[MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatStencil8 width:64 height:64 mipmapped:NO]; sd.usage=MTLTextureUsageRenderTarget; sd.storageMode=MTLStorageModePrivate; rp.stencilAttachment.texture=[d newTextureWithDescriptor:sd];
    id<MTLBuffer> z=[d newBufferWithLength:65536 options:MTLResourceStorageModeShared]; memset(z.contents,0,65536); uint16_t idx[]={0,1,2,3}; id<MTLBuffer> ib=[d newBufferWithBytes:idx length:sizeof idx options:0];
    id<MTLCommandBuffer> cb=[q commandBuffer]; id<MTLRenderCommandEncoder> en=[cb renderCommandEncoderWithDescriptor:rp]; [en setRenderPipelineState:ps];
    for(int i=0;i<8;i++){ [en setVertexBuffer:z offset:0 atIndex:i]; [en setFragmentBuffer:z offset:0 atIndex:i]; }
    [en drawIndexedPrimitives:MTLPrimitiveTypeTriangleStrip indexCount:4 indexType:MTLIndexTypeUInt16 indexBuffer:ib indexBufferOffset:0 instanceCount:1];
    [en endEncoding]; [cb commit]; [cb waitUntilCompleted]; printf("   draw: status %ld %s\n",(long)cb.status,cb.error?cb.error.localizedDescription.UTF8String:"");
  }
}}
