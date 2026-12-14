#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <CoreImage/CoreImage.h>
#import <IOKit/IOKitLib.h>
// CILanczosScaleTransform 0.25 over a 4000x3000 image (CoreImage's lanczosDownH/V), our GPU against the software renderer
static uint8_t *render(CIContext *c, CIImage *img, CGRect r){
  size_t w=r.size.width,h=r.size.height; uint8_t *p=calloc(w*h,4);
  [c render:img toBitmap:p rowBytes:w*4 bounds:r format:kCIFormatRGBA8 colorSpace:nil]; return p;}
int main(int argc,char**argv){@autoreleasepool{
  setvbuf(stdout,NULL,_IOLBF,0);
  NSBundle *b=[NSBundle bundleWithPath:@(argv[1])]; NSError *e=nil;
  if(![b loadAndReturnError:&e]){printf("FAIL bundle %s\n",e.localizedDescription.UTF8String);return 1;}
  io_service_t svc=IOServiceGetMatchingService(kIOMainPortDefault,IOServiceMatching("NVGAccelerator"));
  id<MTLDevice> d=[[b.principalClass alloc] performSelector:@selector(initWithAcceleratorPort:) withObject:(__bridge id)(void*)(uintptr_t)svc];
  if(!d){printf("FAIL device\n");return 1;}
  CIImage *g=[CIFilter filterWithName:@"CILinearGradient" withInputParameters:@{@"inputPoint0":[CIVector vectorWithX:0 Y:0],@"inputPoint1":[CIVector vectorWithX:4000 Y:3000],
     @"inputColor0":[CIColor colorWithRed:1 green:0 blue:0.2 alpha:1],@"inputColor1":[CIColor colorWithRed:0 green:0.8 blue:1 alpha:1]}].outputImage;
  CIImage *n=[[CIFilter filterWithName:@"CIRandomGenerator"].outputImage imageByApplyingFilter:@"CIColorMatrix" withInputParameters:@{@"inputRVector":[CIVector vectorWithX:0.3 Y:0 Z:0 W:0],@"inputGVector":[CIVector vectorWithX:0 Y:0.3 Z:0 W:0],@"inputBVector":[CIVector vectorWithX:0 Y:0 Z:0.3 W:0],@"inputAVector":[CIVector vectorWithX:0 Y:0 Z:0 W:0]}];
  CIImage *src=[[n imageByCompositingOverImage:g] imageByCroppingToRect:CGRectMake(0,0,4000,3000)];
  if(getenv("AFF")) src=[src imageByApplyingTransform:CGAffineTransformMakeScale(0.9,0.9)];
  if(getenv("CLAMP")) src=[[src imageByClampingToExtent] imageByCroppingToRect:src.extent];
  CIImage *o=[src imageByApplyingFilter:@"CILanczosScaleTransform" withInputParameters:@{@"inputScale":@(getenv("SC")?atof(getenv("SC")):0.25),@"inputAspectRatio":@(getenv("AR")?atof(getenv("AR")):1)}];
  CGRect r=CGRectIntegral(o.extent); size_t w=r.size.width,h=r.size.height;
  NSDictionary *opt=@{kCIContextWorkingColorSpace:[NSNull null],kCIContextOutputColorSpace:[NSNull null]};
  CIContext *cg=[CIContext contextWithMTLDevice:d options:opt];
  NSMutableDictionary *so=[opt mutableCopy]; so[kCIContextUseSoftwareRenderer]=@YES; CIContext *cs=[CIContext contextWithOptions:so];
  uint8_t *a=render(cg,o,r),*s=render(cs,o,r);
  int mx=0; size_t big=0,zero=0;
  for(size_t i=0;i<w*h*4;i++){int dd=abs((int)a[i]-(int)s[i]); if(dd>mx)mx=dd; if(dd>8)big++;}
  for(size_t i=0;i<w*h;i++) if(!a[i*4]&&!a[i*4+1]&&!a[i*4+2]&&!a[i*4+3]) zero++;
  size_t c=(h/2*w+w/2)*4;
  printf("lanczos 0.25 %zux%zu: GPU centro %u %u %u %u, SW %u %u %u %u; max diff %d, canales >8: %zu de %zu, pixeles vacios GPU %zu\n",w,h,a[c],a[c+1],a[c+2],a[c+3],s[c],s[c+1],s[c+2],s[c+3],mx,big,w*h*4,zero);
  printf(mx<=8&&zero<w*h/100?"LANCZOS PASS\n":"LANCZOS FAIL\n");
}return 0;}
