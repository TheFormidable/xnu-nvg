#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <IOKit/IOKitLib.h>
// [[base_instance]] and [[instance_id]] in a vertex shader: a fullscreen triangle drawn with baseInstance 7, 1 instance
static NSString *src=@"#include <metal_stdlib>\nusing namespace metal;\nstruct V{float4 p [[position]]; float4 c;};\n"
"vertex V vs(uint i [[vertex_id]], uint bi [[base_instance]], uint ii [[instance_id]]){V o; o.p=float4(i==1?3:-1, i==2?3:-1,0,1); o.c=float4(bi/255.0, ii/255.0, 0, 1); return o;}\n"
"fragment float4 fs(V v [[stage_in]]){return v.c;}\n";
int main(int c,char**v){@autoreleasepool{
 NSBundle *b=[NSBundle bundleWithPath:@(v[1])]; [b load];
 io_service_t s=IOServiceGetMatchingService(kIOMainPortDefault,IOServiceMatching("NVGAccelerator"));
 id<MTLDevice> d=[[b.principalClass alloc] performSelector:@selector(initWithAcceleratorPort:) withObject:(__bridge id)(void*)(uintptr_t)s];
 NSError *e=nil; id<MTLLibrary> L=[d newLibraryWithSource:src options:nil error:&e]; if(!L){printf("BINST FAIL lib\n");return 1;}
 MTLRenderPipelineDescriptor *p=[MTLRenderPipelineDescriptor new]; p.vertexFunction=[L newFunctionWithName:@"vs"]; p.fragmentFunction=[L newFunctionWithName:@"fs"]; p.colorAttachments[0].pixelFormat=MTLPixelFormatRGBA8Unorm;
 id<MTLRenderPipelineState> ps=[d newRenderPipelineStateWithDescriptor:p error:&e]; if(!ps){printf("BINST FAIL pipeline %s\n",e.localizedDescription.UTF8String);return 1;}
 MTLTextureDescriptor *td=[MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm width:8 height:8 mipmapped:NO]; td.usage=MTLTextureUsageRenderTarget; td.storageMode=MTLStorageModeManaged;
 id<MTLTexture> t=[d newTextureWithDescriptor:td];
 MTLRenderPassDescriptor *rp=[MTLRenderPassDescriptor new]; rp.colorAttachments[0].texture=t; rp.colorAttachments[0].loadAction=MTLLoadActionClear; rp.colorAttachments[0].storeAction=MTLStoreActionStore;
 id<MTLCommandBuffer> cb=[[d newCommandQueue] commandBuffer]; id<MTLRenderCommandEncoder> re=[cb renderCommandEncoderWithDescriptor:rp];
 [re setRenderPipelineState:ps]; [re drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3 instanceCount:1 baseInstance:7]; [re endEncoding];
 id<MTLBlitCommandEncoder> be=[cb blitCommandEncoder]; [be synchronizeResource:t]; [be endEncoding]; [cb commit]; [cb waitUntilCompleted];
 uint8_t px[4]; [t getBytes:px bytesPerRow:32 fromRegion:MTLRegionMake2D(4,4,1,1) mipmapLevel:0];
 printf("pixel %d %d %d %d (esperado 7 7 0 255): %s\n",px[0],px[1],px[2],px[3],(px[0]==7&&px[1]==7&&px[3]==255&&!cb.error)?"BINST PASS":"BINST FAIL");}}
