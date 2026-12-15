#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <CoreImage/CoreImage.h>
#import <IOKit/IOKitLib.h>
#include <objc/runtime.h>
int main(int argc,char**argv){@autoreleasepool{
  setvbuf(stdout,NULL,_IOLBF,0);
  NSBundle *b=[NSBundle bundleWithPath:@(argv[1])]; NSError *e=nil;
  if(![b loadAndReturnError:&e]){printf("FAIL bundle %s\n",e.localizedDescription.UTF8String);return 1;}
  io_service_t svc=IOServiceGetMatchingService(kIOMainPortDefault,IOServiceMatching("NVGAccelerator"));
  id<MTLDevice> d=[[b.principalClass alloc] performSelector:@selector(initWithAcceleratorPort:) withObject:(__bridge id)(void*)(uintptr_t)svc];
  if(!d){printf("FAIL device\n");return 1;}
  printf("device %s (%s)\n",d.name.UTF8String,object_getClassName(d));
  CIColorKernel *k=[CIColorKernel kernelWithString:@"kernel vec4 k(__sample s){ return vec4(s.g, s.r, 0.25, 1.0); }"];
  printf("kernelWithString: %s\n",k?"ok":"nil");
  CIImage *src=[CIImage imageWithColor:[CIColor colorWithRed:1 green:0.5 blue:0 alpha:1]];
  src=[src imageByCroppingToRect:CGRectMake(0,0,64,64)];
  CIImage *o=k?[k applyWithExtent:src.extent arguments:@[src]]:src;
  CIImage *o2=[o imageByApplyingFilter:@"CILanczosScaleTransform" withInputParameters:@{@"inputScale":@0.5}];
  CIContext *c=getenv("SW")?[CIContext contextWithOptions:@{kCIContextUseSoftwareRenderer:@YES,kCIContextWorkingColorSpace:[NSNull null],kCIContextOutputColorSpace:[NSNull null]}]:[CIContext contextWithMTLDevice:d options:@{kCIContextWorkingColorSpace:[NSNull null],kCIContextOutputColorSpace:[NSNull null]}];
  for(int i=0;i<2;i++){ CIImage *img=i?o2:o; CGRect r=img.extent;
    CGImageRef cg=[c createCGImage:img fromRect:r];
    if(!cg){printf("img%d: createCGImage nil\n",i);continue;}
    uint8_t px[4]={0}; CGContextRef bc=CGBitmapContextCreate(px,1,1,8,4,CGColorSpaceCreateDeviceRGB(),kCGImageAlphaPremultipliedLast);
    CGContextDrawImage(bc,CGRectMake(-(r.size.width/2),-(r.size.height/2),r.size.width,r.size.height),cg);
    printf("img%d %s %.0fx%.0f centro RGBA %u %u %u %u (esperado ~128 255 64 255)\n",i,i?"lanczos":"kernel",r.size.width,r.size.height,px[0],px[1],px[2],px[3]);
    CGImageRelease(cg); CGContextRelease(bc);}
}return 0;}
