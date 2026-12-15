#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <IOKit/IOKitLib.h>
// threadgroup memory of N bytes through NVGMetal (AIR -> air2nvvm -> NVuc): pipeline creation and a checked dispatch per size
// (the second index wraps with l%n: with 512 B, n=128 < 256 threads)
int main(int argc,char**argv){@autoreleasepool{
  setvbuf(stdout,NULL,_IOLBF,0);
  NSBundle *b=[NSBundle bundleWithPath:@(argv[1])]; NSError *e=nil;
  if(![b loadAndReturnError:&e]){printf("FAIL bundle\n");return 1;}
  io_service_t svc=IOServiceGetMatchingService(kIOMainPortDefault,IOServiceMatching("NVGAccelerator"));
  id<MTLDevice> d=[[b.principalClass alloc] performSelector:@selector(initWithAcceleratorPort:) withObject:(__bridge id)(void*)(uintptr_t)svc];
  id<MTLCommandQueue> q=[d newCommandQueue]; int bad=0;
  int sizes[]={512,4096,16384,32768,40960,49152}; 
  for(int si=0;si<6;si++){ int n=sizes[si]/4; int dyn=argc>2;
    NSString *src=dyn?[NSString stringWithFormat:@"#include <metal_stdlib>\nusing namespace metal;\nkernel void k(device uint *o[[buffer(0)]], threadgroup uint *t[[threadgroup(0)]], uint l[[thread_index_in_threadgroup]], uint g[[thread_position_in_grid]]){ for(uint i=l;i<%d;i+=256) t[i]=i*3u+1u; threadgroup_barrier(mem_flags::mem_threadgroup); o[g]=t[(l*37u+%d-1u)%%%du]+t[%du-1u-l%%%du]; }",n,n,n,n,n]
      :[NSString stringWithFormat:@"#include <metal_stdlib>\nusing namespace metal;\nkernel void k(device uint *o[[buffer(0)]], uint l[[thread_index_in_threadgroup]], uint g[[thread_position_in_grid]]){ threadgroup uint t[%d]; for(uint i=l;i<%d;i+=256) t[i]=i*3u+1u; threadgroup_barrier(mem_flags::mem_threadgroup); o[g]=t[(l*37u+%d-1u)%%%du]+t[%du-1u-l%%%du]; }",n,n,n,n,n,n];
    id<MTLLibrary> lib=[d newLibraryWithSource:src options:nil error:&e];
    id<MTLComputePipelineState> p=lib?[d newComputePipelineStateWithFunction:[lib newFunctionWithName:@"k"] error:&e]:nil;
    if(!p){printf("tg %d %s: pipeline FAIL %s\n",sizes[si],dyn?"dyn":"static",e.localizedDescription.UTF8String);bad=1;continue;}
    id<MTLBuffer> o=[d newBufferWithLength:256*4 options:MTLResourceStorageModeShared]; memset(o.contents,0,256*4);
    id<MTLCommandBuffer> cb=[q commandBuffer]; id<MTLComputeCommandEncoder> ce=[cb computeCommandEncoder];
    [ce setComputePipelineState:p]; [ce setBuffer:o offset:0 atIndex:0]; if(dyn)[ce setThreadgroupMemoryLength:sizes[si] atIndex:0];
    [ce dispatchThreadgroups:MTLSizeMake(1,1,1) threadsPerThreadgroup:MTLSizeMake(256,1,1)]; [ce endEncoding]; [cb commit]; [cb waitUntilCompleted];
    uint32_t *r=o.contents; int ok=1;
    for(uint32_t l=0;l<256;l++){ uint32_t a=(l*37u+n-1u)%n, c=n-1u-l%n; if(r[l]!=a*3u+1u+c*3u+1u){ok=0;break;} }
    printf("tg %d %s: pipeline ok, staticTG %lu, cb %s, result %s\n",sizes[si],dyn?"dyn":"static",(unsigned long)p.staticThreadgroupMemoryLength,cb.error?cb.error.localizedDescription.UTF8String:"ok",ok?"PASS":"FAIL"); if(!ok)bad=1;
  }
  printf(bad?"TGMEM FAIL\n":"TGMEM PASS\n");
}return 0;}
