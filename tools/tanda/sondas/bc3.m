#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <IOKit/IOKitLib.h>
// BC3 texture 128x128 with all mips; a blit of a 4x4 block (16 bytes) into the 2x2 and 1x1 mips (levels 6, 7) and back
int main(int c,char**v){@autoreleasepool{ setvbuf(stdout,NULL,_IOLBF,0);
 NSBundle *b=[NSBundle bundleWithPath:@(v[1])]; [b load];
 io_service_t s=IOServiceGetMatchingService(kIOMainPortDefault,IOServiceMatching("NVGAccelerator"));
 id<MTLDevice> d=[[b.principalClass alloc] performSelector:@selector(initWithAcceleratorPort:) withObject:(__bridge id)(void*)(uintptr_t)s];
 id<MTLCommandQueue> q=[d newCommandQueue]; int bad=0;
 MTLTextureDescriptor *td=[MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBC3_RGBA width:128 height:128 mipmapped:YES];
 td.storageMode=MTLStorageModePrivate; id<MTLTexture> t=[d newTextureWithDescriptor:td];
 if(!t){printf("BC3 FAIL texture\n");return 1;}
 for(NSUInteger lv=5;lv<t.mipmapLevelCount;lv++){
  NSUInteger w=MAX(1u,128u>>lv);
  id<MTLBuffer> src=[d newBufferWithLength:16 options:MTLResourceStorageModeShared], dst=[d newBufferWithLength:16 options:MTLResourceStorageModeShared];
  uint8_t *p=src.contents; for(int i=0;i<16;i++)p[i]=(uint8_t)(0x30+i+lv); memset(dst.contents,0,16);
  id<MTLCommandBuffer> cb=[q commandBuffer]; id<MTLBlitCommandEncoder> be=[cb blitCommandEncoder];
  [be copyFromBuffer:src sourceOffset:0 sourceBytesPerRow:16 sourceBytesPerImage:16 sourceSize:MTLSizeMake(4,4,1) toTexture:t destinationSlice:0 destinationLevel:lv destinationOrigin:MTLOriginMake(0,0,0)];
  [be copyFromTexture:t sourceSlice:0 sourceLevel:lv sourceOrigin:MTLOriginMake(0,0,0) sourceSize:MTLSizeMake(4,4,1) toBuffer:dst destinationOffset:0 destinationBytesPerRow:16 destinationBytesPerImage:16];
  [be endEncoding]; [cb commit]; [cb waitUntilCompleted];
  int ok=!cb.error && !memcmp(src.contents,dst.contents,16);
  printf("level %lu (%lux%lu): %s%s\n",(unsigned long)lv,(unsigned long)w,(unsigned long)w,ok?"PASS":"FAIL",cb.error?[NSString stringWithFormat:@" (%@)",cb.error.localizedDescription].UTF8String:""); if(!ok)bad=1;
 }
 printf(bad?"BC3 FAIL\n":"BC3 PASS\n");}}
