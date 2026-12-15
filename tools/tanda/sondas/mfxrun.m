#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <MetalFX/MetalFX.h>
#import <IOKit/IOKitLib.h>
// MetalFX spatial 960x540 -> 1920x1080 RGBA16F on the device of a given bundle (or the installed one); compare with a bilinear upscale
static float h2f(uint16_t h){ return (float)(*(__fp16*)&h); }
int main(int c,char**v){@autoreleasepool{ setvbuf(stdout,NULL,_IOLBF,0); id<MTLDevice> d;
 if(c>1){ NSBundle *b=[NSBundle bundleWithPath:@(v[1])]; [b load]; io_service_t s=IOServiceGetMatchingService(kIOMainPortDefault,IOServiceMatching("NVGAccelerator"));
   d=[[b.principalClass alloc] performSelector:@selector(initWithAcceleratorPort:) withObject:(__bridge id)(void*)(uintptr_t)s]; } else d=MTLCreateSystemDefaultDevice();
 const int IW=960,IH=540,OW=1920,OH=1080;
 MTLFXSpatialScalerDescriptor *sd=[MTLFXSpatialScalerDescriptor new]; sd.inputWidth=IW; sd.inputHeight=IH; sd.outputWidth=OW; sd.outputHeight=OH;
 sd.colorTextureFormat=MTLPixelFormatRGBA16Float; sd.outputTextureFormat=MTLPixelFormatRGBA16Float; sd.colorProcessingMode=MTLFXSpatialScalerColorProcessingModeLinear;
 id<MTLFXSpatialScaler> sc=[sd newSpatialScalerWithDevice:d]; if(!sc){printf("MFX FAIL scaler nil\n");return 1;}
 MTLTextureDescriptor *ti=[MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA16Float width:IW height:IH mipmapped:NO]; ti.usage=sc.colorTextureUsage|MTLTextureUsageShaderRead; ti.storageMode=MTLStorageModeManaged;
 MTLTextureDescriptor *to=[MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA16Float width:OW height:OH mipmapped:NO]; to.usage=sc.outputTextureUsage; to.storageMode=MTLStorageModePrivate;
 id<MTLTexture> in=[d newTextureWithDescriptor:ti], out=[d newTextureWithDescriptor:to];
 uint16_t *px=malloc(IW*IH*8); for(int y=0;y<IH;y++)for(int x=0;x<IW;x++){ __fp16 r=x/(float)IW, g=y/(float)IH, b=0.5f, a=1; uint16_t *p=px+(y*IW+x)*4; p[0]=*(uint16_t*)&r; p[1]=*(uint16_t*)&g; p[2]=*(uint16_t*)&b; p[3]=*(uint16_t*)&a; }
 [in replaceRegion:MTLRegionMake2D(0,0,IW,IH) mipmapLevel:0 withBytes:px bytesPerRow:IW*8];
 sc.colorTexture=in; sc.outputTexture=out; sc.inputContentWidth=IW; sc.inputContentHeight=IH;
 id<MTLBuffer> rb=[d newBufferWithLength:OW*OH*8 options:MTLResourceStorageModeShared];
 id<MTLCommandBuffer> cb=[[d newCommandQueue] commandBuffer]; [sc encodeToCommandBuffer:cb];
 id<MTLBlitCommandEncoder> be=[cb blitCommandEncoder]; [be copyFromTexture:out sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0,0,0) sourceSize:MTLSizeMake(OW,OH,1) toBuffer:rb destinationOffset:0 destinationBytesPerRow:OW*8 destinationBytesPerImage:OW*OH*8]; [be endEncoding];
 [cb commit]; [cb waitUntilCompleted]; if(cb.error){printf("MFX FAIL cb %s\n",cb.error.localizedDescription.UTF8String);return 1;}
 uint16_t *o=rb.contents; double md=0, sum=0; int n=0;
 for(int y=8;y<OH-8;y+=7)for(int x=8;x<OW-8;x+=7){ float ex=((x+0.5f)/2-0.5f)/IW, ey=((y+0.5f)/2-0.5f)/IH; uint16_t *p=o+(y*OW+x)*4;
   double dr=fabs(h2f(p[0])-ex), dg=fabs(h2f(p[1])-ey); md=fmax(md,fmax(dr,dg)); sum+=dr+dg; n++; }
 uint16_t *ctr=o+((OH/2)*OW+OW/2)*4;
 printf("centro %.3f %.3f %.3f %.3f (esperado ~0.500 0.500 0.500 1); max diff vs bilineal %.4f, media %.5f: %s\n",h2f(ctr[0]),h2f(ctr[1]),h2f(ctr[2]),h2f(ctr[3]),md,sum/(2*n),(md<0.02&&fabs(h2f(ctr[2])-0.5)<0.01)?"MFX PASS":"MFX FAIL"); }}
