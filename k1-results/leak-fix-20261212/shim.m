/* MetalTest with an NVGMetal.bundle that is not installed: in this process only, the Metal device list is the device of the bundle in
 * NVG_TEST_BUNDLE, made on the accelerator service as nvgmetal_present does. Loaded with DYLD_INSERT_LIBRARIES; nothing is installed. */
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <IOKit/IOKitLib.h>
#pragma clang diagnostic ignored "-Warc-performSelector-leaks"
static id<MTLDevice> dev(void)
{
    static id<MTLDevice> d; static dispatch_once_t once;
    dispatch_once(&once, ^{
        const char *p = getenv("NVG_TEST_BUNDLE"); NSError *e = nil;
        NSBundle *b = p ? [NSBundle bundleWithPath:@(p)] : nil;
        if (!b || ![b loadAndReturnError:&e]) { fprintf(stderr, "shim: bundle: %s\n", e.localizedDescription.UTF8String); return; }
        io_service_t s = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching("NVGAccelerator"));
        d = [[b.principalClass alloc] performSelector:@selector(initWithAcceleratorPort:) withObject:(__bridge id)(void *)(uintptr_t)s];
        IOObjectRelease(s);
        fprintf(stderr, "shim: %s from %s\n", d.name.UTF8String, [NSBundle bundleForClass:[(id)d class]].bundlePath.UTF8String);
    });
    return d;
}
static NSArray *all(void) NS_RETURNS_RETAINED;
static NSArray *all(void) { id d = dev(); return d ? [[NSArray alloc] initWithObjects:d, nil] : [NSArray new]; }
static id one(void) NS_RETURNS_RETAINED;
static id one(void) { return dev(); }
__attribute__((used, section("__DATA,__interpose"))) static struct { const void *n, *o; } ip[] = {
    { (const void *)all, (const void *)MTLCopyAllDevices }, { (const void *)one, (const void *)MTLCreateSystemDefaultDevice } };
