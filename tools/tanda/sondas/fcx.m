#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <IOKit/IOKitLib.h>
// ANGLE-like: one MTLFunctionConstantValues (with a constant only the fragment declares) for both stages
static NSString *src=@"#include <metal_stdlib>\nusing namespace metal;\nconstant bool A2C [[function_constant(0)]];\n"
"struct V{float4 p [[position]];};\nvertex V vs(uint i [[vertex_id]]){V o; o.p=float4((i&1)?1:-1,(i&2)?1:-1,0,1); return o;}\n"
"fragment float4 fs(V v [[stage_in]]){return A2C?float4(1,0,0,1):float4(0,1,0,1);}\n";
int main(int c,char**v){@autoreleasepool{
 NSBundle *b=[NSBundle bundleWithPath:@(v[1])]; [b load];
 io_service_t s=IOServiceGetMatchingService(kIOMainPortDefault,IOServiceMatching("NVGAccelerator"));
 id<MTLDevice> d=[[b.principalClass alloc] performSelector:@selector(initWithAcceleratorPort:) withObject:(__bridge id)(void*)(uintptr_t)s];
 NSError *e=nil; id<MTLLibrary> L=[d newLibraryWithSource:src options:nil error:&e]; if(!L){printf("FCX FAIL lib %s\n",e.description.UTF8String);return 1;}
 MTLFunctionConstantValues *fc=[MTLFunctionConstantValues new]; bool t=true; [fc setConstantValue:&t type:MTLDataTypeBool withName:@"A2C"];
 id<MTLFunction> vf=[L newFunctionWithName:@"vs" constantValues:fc error:&e], ff=[L newFunctionWithName:@"fs" constantValues:fc error:&e];
 MTLRenderPipelineDescriptor *p=[MTLRenderPipelineDescriptor new]; p.vertexFunction=vf; p.fragmentFunction=ff; p.colorAttachments[0].pixelFormat=MTLPixelFormatBGRA8Unorm;
 id<MTLRenderPipelineState> ps=[d newRenderPipelineStateWithDescriptor:p error:&e];
 printf(ps?"FCX PASS\n":"FCX FAIL %s\n", ps?"":e.localizedDescription.UTF8String);}}
