// SPDX-License-Identifier: GPL-3.0-only
// cawin: a real window with a translucent material (NSVisualEffectView, within-window) over half white, half black. The
// window server's composed pixels of this own window are read (CGWindowListCreateImage by dlsym: no screen-recording
// permission for one's own window): many levels across the edge = blurred, two = the blur is lost. Every request for a
// tile_* function prints its caller's stack once. Then CAWIN BLUR|STEP|FAIL. Shows a small window for two seconds.
// Link: Foundation, Metal, AppKit, QuartzCore, CoreGraphics.
#import <AppKit/AppKit.h>
#import <Metal/Metal.h>
#import <objc/runtime.h>
#include <dlfcn.h>

static unsigned asked;
static IMP orig_fn;
static id my_newFunction(id self, SEL _cmd, NSString *name)
{
    if ([name hasPrefix:@"tile_"] && !asked++) printf("first tile_ function asked: %s\n%s\n", name.UTF8String,
                                                      [[NSThread.callStackSymbols componentsJoinedByString:@"\n"] UTF8String]);
    return ((id (*)(id, SEL, NSString *))orig_fn)(self, _cmd, name);
}

@interface Half : NSView
@end
@implementation Half
- (void)drawRect:(NSRect)r { [NSColor.blackColor setFill]; NSRectFill(self.bounds); [NSColor.whiteColor setFill]; NSRectFill(NSMakeRect(0, 0, self.bounds.size.width / 2, self.bounds.size.height)); }
@end

int main(void) { @autoreleasepool {
    setvbuf(stdout, NULL, _IOLBF, 0);
    id<MTLDevice> d = MTLCreateSystemDefaultDevice();
    if (!d) { printf("CAWIN FAIL no device\n"); return 1; }
    id<MTLLibrary> any = [d newLibraryWithSource:@"kernel void k() {}" options:nil error:nil];
    Method m = any ? class_getInstanceMethod([any class], @selector(newFunctionWithName:)) : NULL;
    if (m) orig_fn = method_setImplementation(m, (IMP)my_newFunction);
    [NSApplication sharedApplication];
    [NSApp setActivationPolicy:NSApplicationActivationPolicyAccessory];
    NSWindow *win = [[NSWindow alloc] initWithContentRect:NSMakeRect(80, 80, 320, 160) styleMask:NSWindowStyleMaskBorderless backing:NSBackingStoreBuffered defer:NO];
    Half *bg = [[Half alloc] initWithFrame:NSMakeRect(0, 0, 320, 160)]; bg.wantsLayer = YES; win.contentView = bg;
    NSVisualEffectView *fx = [[NSVisualEffectView alloc] initWithFrame:bg.bounds];
    fx.blendingMode = NSVisualEffectBlendingModeWithinWindow; fx.material = NSVisualEffectMaterialHUDWindow; fx.state = NSVisualEffectStateActive;
    [bg addSubview:fx];
    win.level = NSFloatingWindowLevel; [win orderFrontRegardless];
    [[NSRunLoop currentRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:2.0]];
    CGImageRef (*grab)(CGRect, uint32_t, uint32_t, uint32_t) = dlsym(RTLD_DEFAULT, "CGWindowListCreateImage");
    CGImageRef img = grab ? grab(CGRectNull, 1u << 3 /* IncludingWindow */, (uint32_t)win.windowNumber, 1u | 8u /* no framing, nominal */) : NULL;
    printf("tile_ functions asked: %u\n", asked);
    if (!img) { printf("CAWIN FAIL no window image\n"); return 1; }
    const size_t W = CGImageGetWidth(img), H = CGImageGetHeight(img);
    uint8_t *px = calloc(W * H, 4);
    CGColorSpaceRef cs = CGColorSpaceCreateDeviceRGB();
    CGContextRef cg = CGBitmapContextCreate(px, W, H, 8, W * 4, cs, kCGImageAlphaPremultipliedLast);
    CGContextDrawImage(cg, CGRectMake(0, 0, W, H), img);
    int seen[256] = {0}, levels = 0;
    printf("row:");
    for (size_t x = 0; x < W; x++) { const int v = px[(H / 2 * W + x) * 4 + 1]; if (!seen[v]++) levels++; if (x % (W / 16) == 0) printf(" %d", v); }
    const int left = px[(H / 2 * W + 4) * 4 + 1], right = px[(H / 2 * W + W - 5) * 4 + 1];
    printf("\nimage %zux%zu, left %d, right %d, distinct levels %d\n", W, H, left, right, levels);
    printf("CAWIN %s\n", left - right < 8 ? "FAIL both halves alike" : levels > 8 ? "BLUR" : "STEP");
    return left - right < 8;
}}
