#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <MetalPerformanceShaders/MetalPerformanceShaders.h>
#import <IOKit/IOKitLib.h>
// MPSImageLanczosScale 256x256 -> 64x64 on our GPU (S11): the driver of reference saw Apple's Lanczos kernels use explicit
// imageblocks ("Unable to get MPS kernel lanczosVerticalScale", Infuse). If air2nvvm refuses them here, the pipeline log
// says "imageblocks need tile memory" and the encode fails. The input is a horizontal ramp, so the output's column x
// must be close to the ramp at the matching source column.
int main(int argc,char**argv){@autoreleasepool{
  setvbuf(stdout,NULL,_IOLBF,0);
  NSBundle *b=[NSBundle bundleWithPath:@(argv[1])]; NSError *e=nil;
  if(![b loadAndReturnError:&e]){printf("FAIL bundle %s\n",e.localizedDescription.UTF8String);return 1;}
  io_service_t svc=IOServiceGetMatchingService(kIOMainPortDefault,IOServiceMatching("NVGAccelerator"));
  id<MTLDevice> d=[[b.principalClass alloc] performSelector:@selector(initWithAcceleratorPort:) withObject:(__bridge id)(void*)(uintptr_t)svc];
  if(!d){printf("FAIL device\n");return 1;}
  if(!MPSSupportsMTLDevice(d)){printf("MPS no admite el dispositivo (MPSSupportsMTLDevice NO)\nMPSLANCZOS FAIL\n");return 0;}
  const NSUInteger W=256,H=256,w=64,h=64;
  MTLTextureDescriptor *sd=[MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm width:W height:H mipmapped:NO];
  sd.usage=MTLTextureUsageShaderRead; sd.storageMode=MTLStorageModeShared;
  id<MTLTexture> src=[d newTextureWithDescriptor:sd];
  uint8_t *in=malloc(W*H*4);
  for(NSUInteger y=0;y<H;y++)for(NSUInteger x=0;x<W;x++){uint8_t *p=in+(y*W+x)*4;p[0]=(uint8_t)x;p[1]=(uint8_t)(255-x);p[2]=128;p[3]=255;}
  [src replaceRegion:MTLRegionMake2D(0,0,W,H) mipmapLevel:0 withBytes:in bytesPerRow:W*4];
  MTLTextureDescriptor *dd=[MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm width:w height:h mipmapped:NO];
  dd.usage=MTLTextureUsageShaderRead|MTLTextureUsageShaderWrite; dd.storageMode=MTLStorageModeShared;
  id<MTLTexture> dst=[d newTextureWithDescriptor:dd];
  id<MTLCommandQueue> q=[d newCommandQueue]; id<MTLCommandBuffer> cb=[q commandBuffer];
  MPSImageLanczosScale *k=[[MPSImageLanczosScale alloc] initWithDevice:d];
  if(!k){printf("FAIL MPSImageLanczosScale nil\nMPSLANCZOS FAIL\n");return 0;}
  MPSScaleTransform t={(double)w/W,(double)h/H,0,0}; k.scaleTransform=&t;
  @try{[k encodeToCommandBuffer:cb sourceTexture:src destinationTexture:dst];}
  @catch(NSException *x){printf("FAIL encode: %s\nMPSLANCZOS FAIL\n",x.reason.UTF8String);return 0;}
  [cb commit]; [cb waitUntilCompleted];
  if(cb.status!=MTLCommandBufferStatusCompleted){printf("FAIL command buffer %ld %s\nMPSLANCZOS FAIL\n",(long)cb.status,cb.error.localizedDescription.UTF8String);return 0;}
  uint8_t *out=calloc(w*h,4); [dst getBytes:out bytesPerRow:w*4 fromRegion:MTLRegionMake2D(0,0,w,h) mipmapLevel:0];
  int mx=0; size_t zero=0;
  for(NSUInteger y=2;y<h-2;y++)for(NSUInteger x=2;x<w-2;x++){const uint8_t *p=out+(y*w+x)*4; double sx=(x+0.5)*W/w-0.5;
    int er=abs((int)p[0]-(int)(sx+0.5)),eg=abs((int)p[1]-(int)(255-sx+0.5)),eb=abs((int)p[2]-128);
    int m=er>eg?er:eg; if(eb>m)m=eb; if(m>mx)mx=m; if(!p[3])zero++;}
  const uint8_t *c=out+(h/2*w+w/2)*4;
  printf("mpslanczos %lux%lu -> %lux%lu: centro %u %u %u %u; error maximo frente a la rampa %d; pixeles con alfa 0: %zu\n",
         (unsigned long)W,(unsigned long)H,(unsigned long)w,(unsigned long)h,c[0],c[1],c[2],c[3],mx,zero);
  printf(mx<=6&&!zero?"MPSLANCZOS PASS\n":"MPSLANCZOS FAIL\n");
}return 0;}
