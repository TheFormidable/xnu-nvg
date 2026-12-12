#import <Metal/Metal.h>
#import <IOKit/IOKitLib.h>
int main(int argc,char**argv){ @autoreleasepool{
  NSBundle*b=[NSBundle bundleWithPath:@(getenv("NVG_MT_BUNDLE"))]; [b load];
  io_service_t sv=IOServiceGetMatchingService(kIOMainPortDefault,IOServiceMatching("NVGAccelerator"));
  id<MTLDevice> d=[[[b principalClass] alloc] performSelector:@selector(initWithAcceleratorPort:) withObject:(__bridge id)(void*)(uintptr_t)sv];
  NSError*e=nil; id<MTLLibrary> l=[d newLibraryWithURL:[NSURL fileURLWithPath:@"/System/Library/PrivateFrameworks/RenderBox.framework/Resources/default.metallib"] error:&e];
  if(!l){ printf("no library %s\n",e.description.UTF8String); return 2; }
  id<MTLCommandQueue> q=[d newCommandQueue];
  NSString*sys=@"/System/Library/PrivateFrameworks/RenderBox.framework/Resources/archive.metallib";
  id<MTLBinaryArchive>(^open_)(NSString*,NSString*)=^id<MTLBinaryArchive>(NSString*tag,NSString*path){
    MTLBinaryArchiveDescriptor*ad=[MTLBinaryArchiveDescriptor new]; ad.url=path?[NSURL fileURLWithPath:path]:nil; NSError*er=nil;
    id<MTLBinaryArchive>a=[d newBinaryArchiveWithDescriptor:ad error:&er];
    printf("ARCH %s: objeto=%s error=%.200s\n",tag.UTF8String,a?"si":"nil",er?er.localizedDescription.UTF8String:"ninguno"); return a; };
  id<MTLBinaryArchive>a=open_(@"RenderBox",sys);
  MTLRenderPipelineDescriptor*(^desc)(void)=^{ MTLRenderPipelineDescriptor*p=[MTLRenderPipelineDescriptor new]; p.label=@"rb";
    p.vertexFunction=[l newFunctionWithName:@"path_exterior_vertex"]; p.fragmentFunction=[l newFunctionWithName:@"path_exterior_fragment"];
    p.colorAttachments[0].pixelFormat=p.colorAttachments[1].pixelFormat=MTLPixelFormatBGRA8Unorm; p.stencilAttachmentPixelFormat=MTLPixelFormatStencil8; return p; };
  MTLRenderPipelineDescriptor*p=desc(); if(a) p.binaryArchives=@[a];
  id<MTLRenderPipelineState>ps=[d newRenderPipelineStateWithDescriptor:p error:&e];
  printf("PSO con archivo: %s %.300s\n",ps?"ok":"NIL",ps?"":e.localizedDescription.UTF8String);
  if(ps){ MTLRenderPassDescriptor*rp=[MTLRenderPassDescriptor new];
    for(int i=0;i<2;i++){ MTLTextureDescriptor*td=[MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm width:64 height:64 mipmapped:NO]; td.usage=MTLTextureUsageRenderTarget; td.storageMode=MTLStorageModePrivate; rp.colorAttachments[i].texture=[d newTextureWithDescriptor:td]; }
    MTLTextureDescriptor*sd=[MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatStencil8 width:64 height:64 mipmapped:NO]; sd.usage=MTLTextureUsageRenderTarget; sd.storageMode=MTLStorageModePrivate; rp.stencilAttachment.texture=[d newTextureWithDescriptor:sd];
    id<MTLBuffer>z=[d newBufferWithLength:65536 options:MTLResourceStorageModeShared]; memset(z.contents,0,65536); uint16_t idx[]={0,1,2,3}; id<MTLBuffer>ib=[d newBufferWithBytes:idx length:sizeof idx options:0];
    id<MTLCommandBuffer>cb=[q commandBuffer]; id<MTLRenderCommandEncoder>en=[cb renderCommandEncoderWithDescriptor:rp]; [en setRenderPipelineState:ps];
    for(int i=0;i<8;i++){ [en setVertexBuffer:z offset:0 atIndex:i]; [en setFragmentBuffer:z offset:0 atIndex:i]; }
    [en drawIndexedPrimitives:MTLPrimitiveTypeTriangleStrip indexCount:4 indexType:MTLIndexTypeUInt16 indexBuffer:ib indexBufferOffset:0]; [en endEncoding]; [cb commit]; [cb waitUntilCompleted];
    printf("DRAW: status %ld %s\n",(long)cb.status,cb.error?cb.error.localizedDescription.UTF8String:""); }
  NSString*bad=@"damaged.nvgmba"; [[@"NVGMBA01 basura basura basura basura" dataUsingEncoding:NSASCIIStringEncoding] writeToFile:bad atomically:YES]; open_(@"NVGMBA01 dañado",bad);
  id<MTLBinaryArchive>mine=open_(@"vacio nuevo",nil); NSError*er=nil; BOOL add=[mine addRenderPipelineFunctionsWithDescriptor:desc() error:&er];
  BOOL ser=add&&[mine serializeToURL:[NSURL fileURLWithPath:@"mine.nvgmba"] error:&er];
  printf("ARCH propio: add=%d serialize=%d %.200s\n",add,ser,er?er.localizedDescription.UTF8String:"");
  if(ser){ open_(@"propio releido",@"mine.nvgmba"); NSData*m=[NSData dataWithContentsOfFile:@"mine.nvgmba"]; [[m subdataWithRange:NSMakeRange(0,m.length/2)] writeToFile:@"trunc.nvgmba" atomically:YES]; printf("ARCH propio: %lu bytes, magic %.8s\n",(unsigned long)m.length,(const char*)m.bytes); open_(@"propio truncado",@"trunc.nvgmba"); }
}}
