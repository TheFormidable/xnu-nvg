#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <MetalFX/MetalFX.h>
#import <IOKit/IOKitLib.h>
// a proxy in front of our device logs every message MetalFX sends it (scalar answers too)
@interface P : NSProxy { id t; } - (instancetype)initWith:(id)x; @end
@implementation P
- (instancetype)initWith:(id)x { t=x; return self; }
- (NSMethodSignature *)methodSignatureForSelector:(SEL)s { return [t methodSignatureForSelector:s]; }
- (BOOL)respondsToSelector:(SEL)s { BOOL r=[t respondsToSelector:s]; printf("respondsToSelector %s -> %d\n",sel_getName(s),r); return r; }
- (BOOL)conformsToProtocol:(Protocol*)p { return [t conformsToProtocol:p]; }
- (void)forwardInvocation:(NSInvocation *)i { [i invokeWithTarget:t]; NSMethodSignature *g=i.methodSignature; const char *rt=g.methodReturnType;
  char buf[64]="";
  if(rt[0]=='@'){ __unsafe_unretained id r; [i getReturnValue:&r]; snprintf(buf,64,"%s",r?"obj":"NIL"); }
  else if(rt[0]=='B'||rt[0]=='c'){ BOOL r; [i getReturnValue:&r]; snprintf(buf,64,"%d",r); }
  else if(rt[0]=='Q'||rt[0]=='q'){ unsigned long long r; [i getReturnValue:&r]; snprintf(buf,64,"%llu",r); }
  else if(rt[0]=='I'||rt[0]=='i'){ unsigned r; [i getReturnValue:&r]; snprintf(buf,64,"%u",r); }
  else if(rt[0]=='v') snprintf(buf,64,"void"); else snprintf(buf,64,"(%s)",rt);
  char arg[96]=""; if(g.numberOfArguments>2){ const char *at=[g getArgumentTypeAtIndex:2]; if(at[0]=='Q'||at[0]=='q'){unsigned long long a; [i getArgument:&a atIndex:2]; snprintf(arg,96,"%llu",a);} }
  printf("MSG %s(%s) -> %s\n",sel_getName(i.selector),arg,buf);
  if(i.selector==@selector(newComputePipelineStateWithDescriptor:error:)){ __unsafe_unretained MTLComputePipelineDescriptor *pd; [i getArgument:&pd atIndex:2]; NSError * __autoreleasing *ep; [i getArgument:&ep atIndex:3];
    printf("   function %s, threadGroupSizeIsMultipleOfThreadExecutionWidth %d, maxTotalThreads %lu, buffers mutability, linked %lu, error %s\n",pd.computeFunction.name.UTF8String,pd.threadGroupSizeIsMultipleOfThreadExecutionWidth,(unsigned long)pd.maxTotalThreadsPerThreadgroup,(unsigned long)pd.linkedFunctions.functions.count,(ep&&*ep)?(*ep).localizedDescription.UTF8String:"(none)"); } }
@end
int main(int c,char**v){@autoreleasepool{ setvbuf(stdout,NULL,_IOLBF,0);
 NSBundle *bb=[NSBundle bundleWithPath:@(v[1])]; [bb load]; io_service_t s=IOServiceGetMatchingService(kIOMainPortDefault,IOServiceMatching("NVGAccelerator"));
 id d0=[[bb.principalClass alloc] performSelector:@selector(initWithAcceleratorPort:) withObject:(__bridge id)(void*)(uintptr_t)s];
 id<MTLDevice> d=(id<MTLDevice>)[[P alloc] initWith:d0];
 MTLFXSpatialScalerDescriptor *sd=[MTLFXSpatialScalerDescriptor new]; sd.inputWidth=960; sd.inputHeight=540; sd.outputWidth=1920; sd.outputHeight=1080;
 sd.colorTextureFormat=MTLPixelFormatRGBA16Float; sd.outputTextureFormat=MTLPixelFormatRGBA16Float; sd.colorProcessingMode=MTLFXSpatialScalerColorProcessingModeLinear;
 printf("=== supports %d\n",[MTLFXSpatialScalerDescriptor supportsDevice:d]);
 id sc=[sd newSpatialScalerWithDevice:d]; printf("scaler %s\n",sc?"ok":"nil"); }}
