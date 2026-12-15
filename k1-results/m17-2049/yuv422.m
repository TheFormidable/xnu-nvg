#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <IOSurface/IOSurface.h>
#import <IOKit/IOKitLib.h>
// MTLPixelFormatGBGR422 (240: G0 B G1 R) and BGRG422 (241: B G0 R G1), 64x16: replaceRegion, sampled nearest and linear at texel
// centres into RGBA32F, against (R, G_i, B); and textures on IOSurfaces 'yuvs' (Y0 Cb Y1 Cr -> GBGR) and '2vuy' (Cb Y0 Cr Y1 -> BGRG)
static NSString *src=@"#include <metal_stdlib>\nusing namespace metal;\n"
"kernel void k(texture2d<float> t [[texture(0)]], sampler s [[sampler(0)]], device float4 *o [[buffer(0)]], uint2 g [[thread_position_in_grid]]){\n"
" if(g.x>=t.get_width()||g.y>=t.get_height())return; float2 uv=(float2(g)+0.5)/float2(t.get_width(),t.get_height()); o[g.y*t.get_width()+g.x]=t.sample(s,uv);}\n";
static int W=64,H=16;
static int run(id<MTLDevice> d,id<MTLComputePipelineState> ps,id<MTLTexture> t,const uint8_t *mem,size_t pitch,int fmt,const char *what){
 int bad=0; for(int lin=0;lin<2;lin++){ MTLSamplerDescriptor *sd=[MTLSamplerDescriptor new]; sd.minFilter=sd.magFilter=lin?MTLSamplerMinMagFilterLinear:MTLSamplerMinMagFilterNearest;
  id<MTLSamplerState> ss=[d newSamplerStateWithDescriptor:sd]; id<MTLBuffer> ob=[d newBufferWithLength:W*H*16 options:MTLResourceStorageModeShared];
  id<MTLCommandBuffer> cb=[[d newCommandQueue] commandBuffer]; id<MTLComputeCommandEncoder> ce=[cb computeCommandEncoder];
  [ce setComputePipelineState:ps]; [ce setTexture:t atIndex:0]; [ce setSamplerState:ss atIndex:0]; [ce setBuffer:ob offset:0 atIndex:0];
  [ce dispatchThreads:MTLSizeMake(W,H,1) threadsPerThreadgroup:MTLSizeMake(8,8,1)]; [ce endEncoding]; [cb commit]; [cb waitUntilCompleted];
  if(cb.error){printf("%s %s: cb error %s\n",what,lin?"linear":"nearest",cb.error.localizedDescription.UTF8String);bad=1;continue;}
  float *o=ob.contents; double md=0; int wx=-1,wy=-1; float got[4]={0},exp_[4]={0};
  for(int y=0;y<H;y++)for(int x=0;x<W;x++){ int pp=x/2, q=(x&1)?pp+1:pp-1; if(q<0||q>=W/2) q=pp;
    const uint8_t *b=mem+y*pitch+pp*4, *nb=mem+y*pitch+q*4; float G,Bc,Rc;
    /* Metal's rule: G the pixel's own byte; R and B 3/4 of the own pair + 1/4 of the pair on its side, rounded up at the middle */
    int ri=fmt==240?3:2, bi=fmt==240?1:0;
    G=b[fmt==240?((x&1)?2:0):((x&1)?3:1)]; Rc=(3*b[ri]+nb[ri]+2)/4; Bc=(3*b[bi]+nb[bi]+2)/4;
    float e[4]={Rc/255.f,G/255.f,Bc/255.f,1}; float *p=o+(y*W+x)*4;
    for(int c=0;c<4;c++){ double dd=fabs(p[c]-e[c]); if(dd>md){md=dd;wx=x;wy=y;memcpy(got,p,16);memcpy(exp_,e,16);} } }
  int ok=md<0.003; printf("%s %s: max diff %.4f%s", what, lin?"linear":"nearest", md, ok?" PASS\n":"");
  if(!ok){ printf(" FAIL at (%d,%d): got %.3f %.3f %.3f %.3f, expected %.3f %.3f %.3f %.3f\n",wx,wy,got[0],got[1],got[2],got[3],exp_[0],exp_[1],exp_[2],exp_[3]); bad=1; } }
 return bad; }
int main(int c,char**v){@autoreleasepool{ setvbuf(stdout,NULL,_IOLBF,0); id<MTLDevice> d;
 if(c>1){ NSBundle *b=[NSBundle bundleWithPath:@(v[1])]; [b load]; io_service_t s=IOServiceGetMatchingService(kIOMainPortDefault,IOServiceMatching("NVGAccelerator"));
   d=[[b.principalClass alloc] performSelector:@selector(initWithAcceleratorPort:) withObject:(__bridge id)(void*)(uintptr_t)s]; } else d=MTLCreateSystemDefaultDevice();
 NSError *e=nil; id<MTLLibrary> L=[d newLibraryWithSource:src options:nil error:&e]; id<MTLComputePipelineState> ps=[d newComputePipelineStateWithFunction:[L newFunctionWithName:@"k"] error:&e];
 if(!ps){printf("YUV422 FAIL pipeline %s\n",e.localizedDescription.UTF8String);return 1;}
 uint8_t pat[64*2*16]; for(int i=0;i<(int)sizeof pat;i++) pat[i]=(uint8_t)((i*37+11)&0xff); int bad=0;
 for(int f=240;f<=241;f++){ MTLTextureDescriptor *td=[MTLTextureDescriptor texture2DDescriptorWithPixelFormat:(MTLPixelFormat)f width:W height:H mipmapped:NO]; td.usage=MTLTextureUsageShaderRead;
   id<MTLTexture> t=[d newTextureWithDescriptor:td]; char w[64]; snprintf(w,64,"format %d replaceRegion",f);
   if(!t){printf("%s: texture nil\n",w);bad=1;continue;}
   [t replaceRegion:MTLRegionMake2D(0,0,W,H) mipmapLevel:0 withBytes:pat bytesPerRow:W*2];
   uint8_t back[sizeof pat]; memset(back,0,sizeof back); [t getBytes:back bytesPerRow:W*2 fromRegion:MTLRegionMake2D(0,0,W,H) mipmapLevel:0];
   int gb=!memcmp(back,pat,sizeof pat); printf("%s getBytes: %s\n",w,gb?"PASS (igual a lo escrito)":"FAIL"); bad|=!gb;
   bad|=run(d,ps,t,pat,W*2,f,w); }
 struct { const char *cc; uint32_t code; int fmt; } sf[2]={{"yuvs",'yuvs',240},{"2vuy",'2vuy',241}};
 for(int i=0;i<2;i++){ NSDictionary *pr=@{(id)kIOSurfaceWidth:@(W),(id)kIOSurfaceHeight:@(H),(id)kIOSurfaceBytesPerElement:@4,(id)kIOSurfaceElementWidth:@2,(id)kIOSurfacePixelFormat:@(sf[i].code)};
   IOSurfaceRef s=IOSurfaceCreate((__bridge CFDictionaryRef)pr); IOSurfaceLock(s,0,NULL); uint8_t *m=IOSurfaceGetBaseAddress(s); size_t pitch=IOSurfaceGetBytesPerRow(s);
   for(int y=0;y<H;y++) memcpy(m+y*pitch,pat+y*W*2,W*2); IOSurfaceUnlock(s,0,NULL);
   MTLTextureDescriptor *td=[MTLTextureDescriptor texture2DDescriptorWithPixelFormat:(MTLPixelFormat)sf[i].fmt width:W height:H mipmapped:NO]; td.usage=MTLTextureUsageShaderRead; td.storageMode=MTLStorageModeShared;
   id<MTLTexture> t=[d newTextureWithDescriptor:td iosurface:s plane:0]; char w[64]; snprintf(w,64,"IOSurface '%s' (pitch %zu) as %d",sf[i].cc,pitch,sf[i].fmt);
   if(!t){printf("%s: texture nil\n",w);bad=1;continue;}
   IOSurfaceLock(s,kIOSurfaceLockReadOnly,NULL); bad|=run(d,ps,t,IOSurfaceGetBaseAddress(s),pitch,sf[i].fmt,w); IOSurfaceUnlock(s,kIOSurfaceLockReadOnly,NULL);
   /* the CPU writes the surface again (its seed moves): the next command buffer must sample the new bytes */
   IOSurfaceLock(s,0,NULL); m=IOSurfaceGetBaseAddress(s); for(int y=0;y<H;y++)for(int x=0;x<W*2;x++) m[y*pitch+x]=(uint8_t)(255-pat[y*W*2+x]); IOSurfaceUnlock(s,0,NULL);
   char w2[80]; snprintf(w2,80,"%s, rewritten",w);
   IOSurfaceLock(s,kIOSurfaceLockReadOnly,NULL); bad|=run(d,ps,t,IOSurfaceGetBaseAddress(s),pitch,sf[i].fmt,w2); IOSurfaceUnlock(s,kIOSurfaceLockReadOnly,NULL); }
 printf(bad?"YUV422 FAIL\n":"YUV422 PASS\n"); }}
