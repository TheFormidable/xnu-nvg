// DYLD_INSERT: the default Metal device of this process is the one of the bundle in $NVG_ALT
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <IOKit/IOKitLib.h>
static id<MTLDevice> altDevice(void) {
    static id<MTLDevice> d; static dispatch_once_t once;
    dispatch_once(&once, ^{
        NSBundle *b = [NSBundle bundleWithPath:@(getenv("NVG_ALT") ?: "")];
        io_service_t s = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching("NVGAccelerator"));
        if (b && s && [b load]) d = [[b.principalClass alloc] performSelector:NSSelectorFromString(@"initWithAcceleratorPort:") withObject:(__bridge id)(void *)(uintptr_t)s];
        fprintf(stderr, "swap: device %s from %s\n", d ? d.name.UTF8String : "NONE", getenv("NVG_ALT") ?: "?");
        if (!d) exit(3);
    });
    return d;
}
static id<MTLDevice> myCreate(void) { return altDevice(); }
static NSArray *myCopyAll(void) { return [[NSArray alloc] initWithObjects:altDevice(), nil]; }
__attribute__((used, section("__DATA,__interpose"))) static struct { const void *r, *o; } in[] = {
    { (const void *)myCreate, (const void *)MTLCreateSystemDefaultDevice },
    { (const void *)myCopyAll, (const void *)MTLCopyAllDevices },
};
