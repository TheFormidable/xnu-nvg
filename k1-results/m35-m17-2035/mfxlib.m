#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
// how MetalFX's library reaches our device: by URL, by bundle, by data; the functions it holds and newFunctionWithName:
int main(){@autoreleasepool{ setvbuf(stdout,NULL,_IOLBF,0);
 id<MTLDevice> d=MTLCreateSystemDefaultDevice(); printf("device %s (%s)\n",d.name.UTF8String,NSStringFromClass([d class]).UTF8String);
 NSString *p=@"/System/Library/Frameworks/MetalFX.framework/Versions/A/Resources/default.metallib"; NSError *e=nil;
 NSBundle *b=[NSBundle bundleWithPath:@"/System/Library/Frameworks/MetalFX.framework"];
 id<MTLLibrary> L1=[d newLibraryWithURL:[NSURL fileURLWithPath:p] error:&e]; printf("URL: %s %s\n",L1?NSStringFromClass([L1 class]).UTF8String:"nil",e?e.localizedDescription.UTF8String:"");
 e=nil; id<MTLLibrary> L2=[d newDefaultLibraryWithBundle:b error:&e]; printf("bundle: %s %s\n",L2?NSStringFromClass([L2 class]).UTF8String:"nil",e?e.localizedDescription.UTF8String:"");
 NSData *dat=[NSData dataWithContentsOfFile:p]; dispatch_data_t dd=dispatch_data_create(dat.bytes,dat.length,nil,DISPATCH_DATA_DESTRUCTOR_DEFAULT);
 e=nil; id<MTLLibrary> L3=[d newLibraryWithData:dd error:&e]; printf("data: %s %s\n",L3?NSStringFromClass([L3 class]).UTF8String:"nil",e?e.localizedDescription.UTF8String:"");
 id<MTLLibrary> L=L1?:L2?:L3; if(!L)return 1;
 NSArray *names=L.functionNames; printf("%lu functions\n",(unsigned long)names.count); int nil1=0, nilfc=0, ok=0;
 for(NSString *n in names){ id<MTLFunction> f=[L newFunctionWithName:n];
   if(!f){nil1++; printf("  nil: %s\n",n.UTF8String); continue;}
   ok++; if(f.functionConstantsDictionary.count){ e=nil; MTLFunctionConstantValues *v=[MTLFunctionConstantValues new];
     id<MTLFunction> g=[L newFunctionWithName:n constantValues:v error:&e]; if(!g){nilfc++; if(nilfc<4)printf("  fc nil: %s (%lu constants) %s\n",n.UTF8String,(unsigned long)f.functionConstantsDictionary.count,e.localizedDescription.UTF8String);} }
   if(ok<4) printf("  ok: %s type %lu\n",n.UTF8String,(unsigned long)f.functionType); }
 printf("newFunctionWithName: %d ok, %d nil; constantValues nil %d\n",ok,nil1,nilfc);
 for(NSString *n in @[@"MFX_NPVertex",@"MFX_ScaleFragmentV1"]) printf("probe %s -> %s\n",n.UTF8String,[L newFunctionWithName:n]?"ok":"nil");
 }}
