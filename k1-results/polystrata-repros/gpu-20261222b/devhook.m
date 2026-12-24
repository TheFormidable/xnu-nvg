// DYLD_INSERT_LIBRARIES=devhook.dylib NVG_BUNDLE=<NVGMetal.bundle>: MTLCreateSystemDefaultDevice returns that bundle's device
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <IOKit/IOKitLib.h>
static id<MTLDevice> my_default(void) {
    static id<MTLDevice> dev;
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        const char *p = getenv("NVG_BUNDLE");
        NSBundle *b = p ? [NSBundle bundleWithPath:@(p)] : nil; NSError *e = nil;
        if (!b || ![b loadAndReturnError:&e]) { fprintf(stderr, "devhook: bundle %s no carga\n", p ?: "(null)"); return; }
        io_service_t svc = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching("NVGAccelerator"));
        if (!svc) { fprintf(stderr, "devhook: sin NVGAccelerator\n"); return; }
        dev = [[b.principalClass alloc] performSelector:@selector(initWithAcceleratorPort:) withObject:(__bridge id)(void *)(uintptr_t)svc];
        IOObjectRelease(svc);
        fprintf(stderr, "devhook: device %s del bundle %s\n", dev ? dev.name.UTF8String : "nil", p);
    });
    return dev;
}
__attribute__((used)) static struct { const void *n, *o; } interposers[] __attribute__((section("__DATA,__interpose"))) = {
    { (const void *)my_default, (const void *)MTLCreateSystemDefaultDevice } };
