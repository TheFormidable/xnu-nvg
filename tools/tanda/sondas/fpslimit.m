#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <IOKit/IOKitLib.h>
#include <mach/mach_time.h>
// M32: NVG_FPS_LIMIT. 61 presentDrawable con límite 50: deben tardar >= 1,15 s (60 intervalos de 20 ms); sin límite, mucho menos.
@interface FakeDrawable : NSObject <MTLDrawable> @end
@implementation FakeDrawable
- (void)present {}
- (void)presentAtTime:(CFTimeInterval)t { (void)t; }
- (void)presentAfterMinimumDuration:(CFTimeInterval)d { (void)d; }
- (void)addPresentedHandler:(MTLDrawablePresentedHandler)h { (void)h; }
- (CFTimeInterval)presentedTime { return 0; }
- (NSUInteger)drawableID { return 1; }
@end
int main(int c, char **v) { @autoreleasepool {
 setenv("NVG_FPS_LIMIT", "fpslimit=50,*=0", 1);
 NSBundle *b = [NSBundle bundleWithPath:@(v[1])]; [b load];
 io_service_t s = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching("NVGAccelerator"));
 id<MTLDevice> d = [[b.principalClass alloc] performSelector:@selector(initWithAcceleratorPort:) withObject:(__bridge id)(void *)(uintptr_t)s];
 if (!d) { printf("FPSLIMIT FAIL device nil\n"); return 1; }
 id<MTLCommandQueue> q = [d newCommandQueue]; FakeDrawable *fd = [FakeDrawable new];
 mach_timebase_info_data_t tb; mach_timebase_info(&tb);
 uint64_t a = 0;
 for (int i = 0; i < 61; i++) {
  if (i == 1) a = mach_absolute_time();
  id<MTLCommandBuffer> cb = [q commandBuffer]; [cb presentDrawable:fd]; [cb commit];
 }
 double secs = (double)(mach_absolute_time() - a) * tb.numer / tb.denom / 1e9;
 printf("60 presentaciones con límite 50: %.3f s (esperado >= 1,15)\n", secs);
 printf(secs >= 1.15 && secs < 2.0 ? "FPSLIMIT PASS\n" : "FPSLIMIT FAIL\n");
 return !(secs >= 1.15 && secs < 2.0);
}}
