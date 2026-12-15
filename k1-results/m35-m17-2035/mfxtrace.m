#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <MetalFX/MetalFX.h>
#import <objc/runtime.h>
// trace what MetalFX asks our device and libraries for, then newSpatialScalerWithDevice: (aborts where MetalTest aborts)
static void wrap1(Class c, SEL s){ Method m=class_getInstanceMethod(c,s); if(!m){printf("  (%s has no %s)\n",class_getName(c),sel_getName(s));return;} IMP o=method_getImplementation(m);
 const char *nm=sel_getName(s); int args=0; for(const char *p=nm;*p;p++) if(*p==':')args++;
 IMP n=NULL;
 if(args==0) n=imp_implementationWithBlock(^id(id self){ id r=((id(*)(id,SEL))o)(self,s); printf("TRACE %s %s -> %s\n",class_getName(object_getClass(self)),nm,r?class_getName(object_getClass(r)):"nil"); return r;});
 if(args==1) n=imp_implementationWithBlock(^id(id self,id a){ id r=((id(*)(id,SEL,id))o)(self,s,a); printf("TRACE %s %s(%s) -> %s\n",class_getName(object_getClass(self)),nm,[[[a description] description] substringToIndex:MIN((NSUInteger)120,[[a description] length])].UTF8String,r?class_getName(object_getClass(r)):"nil"); return r;});
 if(args==2) n=imp_implementationWithBlock(^id(id self,id a,id b){ NSError *E=nil; NSError **ep=(NSError**)b; if(!ep)ep=&E; id r=((id(*)(id,SEL,id,NSError**))o)(self,s,a,ep); if(!r&&*ep)printf("  error: %s\n",[[*ep description] UTF8String]); printf("TRACE %s %s(%s) -> %s\n",class_getName(object_getClass(self)),nm,[[[a description] description] substringToIndex:MIN((NSUInteger)160,[[a description] length])].UTF8String,r?class_getName(object_getClass(r)):"nil"); return r;});
 if(args==3) n=imp_implementationWithBlock(^id(id self,id a,id b,id cc){ id r=((id(*)(id,SEL,id,id,id))o)(self,s,a,b,cc); printf("TRACE %s %s(%s) -> %s\n",class_getName(object_getClass(self)),nm,[[[a description] description] substringToIndex:MIN((NSUInteger)120,[[a description] length])].UTF8String,r?class_getName(object_getClass(r)):"nil"); return r;});
 method_setImplementation(m,n); }
int main(){@autoreleasepool{ setvbuf(stdout,NULL,_IOLBF,0);
 id<MTLDevice> d=MTLCreateSystemDefaultDevice(); Class D=object_getClass(d); Class L=NSClassFromString(@"NVGMTLLibrary");
 for(NSString *s in @[@"newDefaultLibrary",@"newDefaultLibraryWithBundle:error:",@"newLibraryWithURL:error:",@"newLibraryWithFile:error:",@"newLibraryWithData:error:",@"newLibraryWithSource:options:error:",@"newComputePipelineStateWithFunction:error:",@"newComputePipelineStateWithDescriptor:options:reflection:error:",@"newRenderPipelineStateWithDescriptor:error:",@"newLibraryWithStitchedDescriptor:error:",@"newBinaryArchiveWithDescriptor:error:",@"newDynamicLibrary:error:",@"newDynamicLibraryWithURL:error:"]) wrap1(D,NSSelectorFromString(s));
 for(NSString *s in @[@"newFunctionWithName:",@"newFunctionWithName:constantValues:error:",@"newFunctionWithDescriptor:error:",@"newIntersectionFunctionWithDescriptor:error:",@"newExternFunctionWithName:"]) wrap1(L,NSSelectorFromString(s));
 MTLFXSpatialScalerDescriptor *sd=[MTLFXSpatialScalerDescriptor new]; sd.inputWidth=960; sd.inputHeight=540; sd.outputWidth=1920; sd.outputHeight=1080;
 sd.colorTextureFormat=MTLPixelFormatRGBA16Float; sd.outputTextureFormat=MTLPixelFormatRGBA16Float; sd.colorProcessingMode=MTLFXSpatialScalerColorProcessingModePerceptual;
 printf("supports: %d\n",[MTLFXSpatialScalerDescriptor supportsDevice:d]);
 id s=[sd newSpatialScalerWithDevice:d]; printf("scaler %s\n",s?"ok":"nil"); }}
