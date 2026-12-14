#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <IOKit/IOKitLib.h>
// texture on a buffer: BGRA8 16x12 (rows of 64 B) at offset 1968 (the WindowServer case of K1 0645/0648)
int main(int c,char**v){@autoreleasepool{
 NSBundle *b=[NSBundle bundleWithPath:@(v[1])]; [b load];
 io_service_t s=IOServiceGetMatchingService(kIOMainPortDefault,IOServiceMatching("NVGAccelerator"));
 id<MTLDevice> d=[[b.principalClass alloc] performSelector:@selector(initWithAcceleratorPort:) withObject:(__bridge id)(void*)(uintptr_t)s];
 const NSUInteger W=16,H=12,R=64,OFF=1968,N=R*H; int bad=0;
 id<MTLBuffer> buf=[d newBufferWithLength:OFF+N+256 options:MTLResourceStorageModeShared];
 MTLTextureDescriptor *td=[MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm width:W height:H mipmapped:NO];
 td.storageMode=MTLStorageModeShared; td.usage=MTLTextureUsageShaderRead|MTLTextureUsageShaderWrite;
 id<MTLTexture> t=[buf newTextureWithDescriptor:td offset:OFF bytesPerRow:R];
 if(!t){printf("BUFTEX FAIL texture nil\n");return 1;}
 uint8_t *p=(uint8_t*)buf.contents+OFF; for(NSUInteger i=0;i<N;i++)p[i]=(uint8_t)(i*7+3);
 id<MTLBuffer> out=[d newBufferWithLength:N options:MTLResourceStorageModeShared], in=[d newBufferWithLength:N options:MTLResourceStorageModeShared];
 uint8_t *q=in.contents; for(NSUInteger i=0;i<N;i++)q[i]=(uint8_t)(i*13+5);
 id<MTLCommandQueue> cq=[d newCommandQueue];
 id<MTLCommandBuffer> cb=[cq commandBuffer]; id<MTLBlitCommandEncoder> be=[cb blitCommandEncoder];
 [be copyFromTexture:t sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0,0,0) sourceSize:MTLSizeMake(W,H,1) toBuffer:out destinationOffset:0 destinationBytesPerRow:R destinationBytesPerImage:N];
 [be endEncoding]; [cb commit]; [cb waitUntilCompleted];
 int rd=!cb.error && !memcmp(out.contents,p,N); printf("read (CPU write -> GPU read): %s%s\n",rd?"PASS":"FAIL",cb.error?cb.error.localizedDescription.UTF8String:""); bad|=!rd;
 cb=[cq commandBuffer]; be=[cb blitCommandEncoder];
 [be copyFromBuffer:in sourceOffset:0 sourceBytesPerRow:R sourceBytesPerImage:N sourceSize:MTLSizeMake(W,H,1) toTexture:t destinationSlice:0 destinationLevel:0 destinationOrigin:MTLOriginMake(0,0,0)];
 [be endEncoding]; [cb commit]; [cb waitUntilCompleted];
 int wr=!cb.error && !memcmp(in.contents,p,N); printf("write (GPU write -> CPU read): %s%s\n",wr?"PASS":"FAIL",cb.error?cb.error.localizedDescription.UTF8String:""); bad|=!wr;
 uint8_t g[64]; [t getBytes:g bytesPerRow:R fromRegion:MTLRegionMake2D(0,0,W,1) mipmapLevel:0];
 int gb=!memcmp(g,q,64); printf("getBytes: %s\n",gb?"PASS":"FAIL"); bad|=!gb;
 printf(bad?"BUFTEX FAIL\n":"BUFTEX PASS\n");}}
