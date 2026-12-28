// SPDX-License-Identifier: GPL-3.0-only
// M32 + NVMetrics: el límite en vivo (notificación org.nvmetrics.nvg.limit) y los tiempos publicados por el proceso
// (org.nvmetrics.nvg.fps.<pid>). 150 presentDrawable con límite 50 deben tardar ~3 s y publicar ~50 cps.
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <IOKit/IOKitLib.h>
#include <mach/mach_time.h>
#include <notify.h>
#include <unistd.h>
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
    if (c < 2) return 2;
    unsetenv("NVG_FPS_LIMIT");
    NSBundle *b = [NSBundle bundleWithPath:@(v[1])]; [b load];
    io_service_t s = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching("NVGAccelerator"));
    id<MTLDevice> d = [[b.principalClass alloc] performSelector:@selector(initWithAcceleratorPort:) withObject:(__bridge id)(void *)(uintptr_t)s];
    if (!d) { printf("FPSSTATS FAIL device nil\n"); return 1; }
    int limit = 0, mine = 0; uint64_t state = 0; char name[64];
    notify_register_check("org.nvmetrics.nvg.limit", &limit); notify_set_state(limit, 50);
    snprintf(name, sizeof name, "org.nvmetrics.nvg.fps.%d", getpid()); notify_register_check(name, &mine);
    id<MTLCommandQueue> q = [d newCommandQueue]; FakeDrawable *fd = [FakeDrawable new];
    mach_timebase_info_data_t tb; mach_timebase_info(&tb);
    const uint64_t a = mach_absolute_time();
    for (int i = 0; i < 150; i++) { id<MTLCommandBuffer> cb = [q commandBuffer]; [cb presentDrawable:fd]; [cb commit]; }
    const double secs = (double)(mach_absolute_time() - a) * tb.numer / tb.denom / 1e9;
    notify_get_state(mine, &state);
    notify_set_state(limit, 0);
    const double fps = (state & 0xffff) / 10.0, ms = (state >> 16 & 0xffff) / 100.0, low = (state >> 32 & 0xffff) / 100.0;
    const int ok = secs > 2.8 && secs < 3.6 && fps > 45 && fps < 55;
    printf("150 presentaciones: %.2f s; publicado %.1f cps, %.1f ms, 1%% %.1f ms\n%s\n", secs, fps, ms, low,
           ok ? "FPSSTATS PASS" : "FPSSTATS FAIL");
    return !ok;
}}
