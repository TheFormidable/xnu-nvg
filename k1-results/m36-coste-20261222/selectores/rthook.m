#import <Foundation/Foundation.h>
#import <AppKit/AppKit.h>
#import <Metal/Metal.h>
#import <MetalKit/MetalKit.h>
#import <QuartzCore/QuartzCore.h>
#import <CoreImage/CoreImage.h>
#import <MetalPerformanceShaders/MetalPerformanceShaders.h>
#import <IOKit/IOKitLib.h>
#include <objc/runtime.h>
#include <execinfo.h>
#include <dlfcn.h>
static const char *phase = "init";
static IMP orig[3]; static const char *names[3] = { "supportsRaytracing", "supportsRaytracingFromRender", "accelerationStructureSizesWithDescriptor:" };
static void who(int k) { void *bt[4]; int n = backtrace(bt, 4); Dl_info i = {0}; if (n > 2) dladdr(bt[2], &i);
  printf("HOOK %s fase=%s llamador=%s (%s)\n", names[k], phase, i.dli_sname ? i.dli_sname : "?", i.dli_fname ? strrchr(i.dli_fname, '/') + 1 : "?"); fflush(stdout); }
static BOOL h0(id s, SEL c) { who(0); return ((BOOL (*)(id, SEL))orig[0])(s, c); }
static BOOL h1(id s, SEL c) { who(1); return ((BOOL (*)(id, SEL))orig[1])(s, c); }
static MTLAccelerationStructureSizes h2(id s, SEL c, id d) { who(2); return ((MTLAccelerationStructureSizes (*)(id, SEL, id))orig[2])(s, c, d); }
int main(int argc, char **argv) {
  @autoreleasepool {
    NSError *err = nil; NSBundle *b = [NSBundle bundleWithPath:@(argv[1])];
    if (![b loadAndReturnError:&err]) { printf("FAIL bundle\n"); return 1; }
    io_service_t svc = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching("NVGAccelerator"));
    id<MTLDevice> d = [[b.principalClass alloc] performSelector:@selector(initWithAcceleratorPort:) withObject:(__bridge id)(void *)(uintptr_t)svc];
    if (!d) { printf("FAIL device\n"); return 1; }
    IMP hs[3] = { (IMP)h0, (IMP)h1, (IMP)h2 };
    for (int k = 0; k < 3; k++) { Method m = class_getInstanceMethod([d class], sel_registerName(names[k]));
      if (m) orig[k] = method_setImplementation(m, hs[k]); printf("clase %s %s: %s\n", class_getName([d class]), names[k], m ? "enganchado" : "no implementado"); }
    phase = "newCommandQueue"; id<MTLCommandQueue> q = [d newCommandQueue]; printf("PASO cola creada %p\n", (__bridge void *)q);
    phase = "MPSSupportsMTLDevice"; printf("PASO MPSSupportsMTLDevice %d\n", MPSSupportsMTLDevice(d));
    phase = "CIContext"; CIContext *ci = [CIContext contextWithMTLDevice:d]; CIImage *im = [CIImage imageWithColor:[CIColor colorWithRed:1 green:0 blue:0]];
    CGImageRef cg = [ci createCGImage:[im imageByCroppingToRect:CGRectMake(0,0,8,8)] fromRect:CGRectMake(0,0,8,8)]; printf("PASO CIContext render %s\n", cg ? "ok" : "nil"); if (cg) CGImageRelease(cg);
    phase = "CAMetalLayer"; CAMetalLayer *l = [CAMetalLayer layer]; l.device = d; l.drawableSize = CGSizeMake(64, 64); printf("PASO CAMetalLayer\n");
    phase = "MTKView"; [NSApplication sharedApplication];
    NSWindow *w = [[NSWindow alloc] initWithContentRect:NSMakeRect(0,0,64,64) styleMask:NSWindowStyleMaskBorderless backing:NSBackingStoreBuffered defer:NO];
    MTKView *v = [[MTKView alloc] initWithFrame:NSMakeRect(0,0,64,64) device:d]; w.contentView = v; [w orderFront:nil]; printf("PASO MTKView\n");
    phase = "MTKTextureLoader"; MTKTextureLoader *tl = [[MTKTextureLoader alloc] initWithDevice:d]; (void)tl; printf("PASO MTKTextureLoader\n");
    phase = "MPSImageGaussianBlur"; MPSImageGaussianBlur *g = [[MPSImageGaussianBlur alloc] initWithDevice:d sigma:1]; printf("PASO MPS blur %s\n", g ? "ok" : "nil");
    phase = "fin"; printf("RTHOOK fin\n");
  }
  return 0;
}
