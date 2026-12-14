#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <CoreImage/CoreImage.h>
#include <dlfcn.h>
#include <objc/runtime.h>
int main(int argc,char**argv){@autoreleasepool{
  if(argc>1){void*h=dlopen(argv[1],RTLD_NOW|RTLD_GLOBAL);printf("dlopen %s: %s\n",argv[1],h?"ok":dlerror());}
  id<MTLDevice> d=MTLCreateSystemDefaultDevice(); Dl_info i={0};
  if(d) dladdr((__bridge void*)[d class],&i);
  printf("device %s class %s from %s\n",d?d.name.UTF8String:"nil",d?class_getName([d class]):"-",i.dli_fname?i.dli_fname:"?");
  CIColorKernel*k=[CIColorKernel kernelWithString:@"kernel vec4 clampA(__sample s){ return vec4(s.rgb, clamp(s.a,0.0,1.0)); }"];
  printf("kernelWithString: %s\n",k?"ok":"nil");
  CIImage*im=[CIImage imageWithColor:[CIColor colorWithRed:1 green:0 blue:0 alpha:1]];
  CIImage*o=[k applyWithExtent:CGRectMake(0,0,4,4) arguments:@[im]];
  CIContext*c=[CIContext contextWithMTLDevice:d]; uint8_t px[64]={0};
  [c render:o toBitmap:px rowBytes:16 bounds:CGRectMake(0,0,4,4) format:kCIFormatRGBA8 colorSpace:nil];
  printf("render px0 %u %u %u %u\n",px[0],px[1],px[2],px[3]); }return 0;}
