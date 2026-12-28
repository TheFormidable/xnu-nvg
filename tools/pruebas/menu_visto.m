// SPDX-License-Identifier: GPL-3.0-only
// tools/pruebas/menu_visto.m (menu_dock.sh): time from a right click on a Dock icon to the menu seen on screen.
// Read only: it watches the mouse buttons, the window list and the composed screen (ScreenCaptureKit); the person does
// the clicks. Two independent times per click: the menu window in CGWindowList, and pixels changing inside that window's
// rectangle. It names the icon and saves a PNG of what was on screen. "--auto Title..." opens the menus itself (AX).
// Usage: menu_visto [output-dir] [--auto Title...]
// Needs Screen Recording for the program that launches it (Terminal). Dock at the bottom, no video playing.
#import <AppKit/AppKit.h>
#import <CoreMedia/CoreMedia.h>
#import <ScreenCaptureKit/ScreenCaptureKit.h>
#include <libproc.h>
#include <mach/mach_time.h>

#define STEP 4            /* one pixel in STEP x STEP is compared */
#define CLICKS 12
#define SECONDS 240
#define KEEP 240          /* frames kept after a click */
static int gw, gh;                                    /* grid size */
static uint8_t *cur, *base, *kept[KEEP];              /* green channel: latest frame, at the click, after it */
static uint64_t kt[KEEP];
static int nkept, have, recording;
static CVPixelBufferRef latest;                       /* the last frame, full size, for the PNG */
static mach_timebase_info_data_t tb;
static double ms(uint64_t a, uint64_t b) { return (double)((int64_t)(b - a)) * tb.numer / tb.denom / 1e6; }

@interface Watch : NSObject <SCStreamOutput, SCStreamDelegate>
@end
@implementation Watch
- (void)stream:(SCStream *)s didStopWithError:(NSError *)e { fprintf(stderr, "captura parada: %s\n", e.localizedDescription.UTF8String); exit(1); }
- (void)stream:(SCStream *)s didOutputSampleBuffer:(CMSampleBufferRef)sb ofType:(SCStreamOutputType)type {
    if (type != SCStreamOutputTypeScreen) return;
    NSArray *a = (__bridge NSArray *)CMSampleBufferGetSampleAttachmentsArray(sb, false);
    NSDictionary *d = a.firstObject;
    if ([d[SCStreamFrameInfoStatus] integerValue] != SCFrameStatusComplete) return;
    CVImageBufferRef pb = CMSampleBufferGetImageBuffer(sb);
    if (!pb) return;
    CVPixelBufferLockBaseAddress(pb, kCVPixelBufferLock_ReadOnly);
    const uint8_t *p = CVPixelBufferGetBaseAddress(pb);
    size_t bpr = CVPixelBufferGetBytesPerRow(pb);
    for (int y = 0; y < gh; y++)
        for (int x = 0; x < gw; x++) cur[y * gw + x] = p[(size_t)y * STEP * bpr + (size_t)x * STEP * 4 + 1];
    CVPixelBufferUnlockBaseAddress(pb, kCVPixelBufferLock_ReadOnly);
    CVPixelBufferRetain(pb); if (latest) CVPixelBufferRelease(latest); latest = pb;
    have = 1;
    if (recording && nkept < KEEP) {
        memcpy(kept[nkept], cur, (size_t)gw * gh);
        kt[nkept++] = [d[SCStreamFrameInfoDisplayTime] unsignedLongLongValue];
    }
}
@end

/* the Dock's and DockHelper's windows on screen that are menus (pop-up level): number -> bounds */
static NSDictionary<NSNumber *, NSValue *> *menus(void) {
    NSMutableDictionary *m = [NSMutableDictionary dictionary];
    NSArray *l = CFBridgingRelease(CGWindowListCopyWindowInfo(kCGWindowListOptionOnScreenOnly, kCGNullWindowID));
    for (NSDictionary *w in l) {
        NSString *o = w[(id)kCGWindowOwnerName];
        if (![o isEqual:@"Dock"] && ![o isEqual:@"DockHelper"]) continue;
        if ([w[(id)kCGWindowLayer] intValue] != kCGPopUpMenuWindowLevel) continue;
        CGRect r; CGRectMakeWithDictionaryRepresentation((__bridge CFDictionaryRef)w[(id)kCGWindowBounds], &r);
        m[w[(id)kCGWindowNumber]] = [NSValue valueWithRect:r];
    }
    return m;
}

static id axv(AXUIElementRef e, CFStringRef a) { CFTypeRef v = NULL; AXUIElementCopyAttributeValue(e, a, &v); return CFBridgingRelease(v); }
static NSArray *dockitems(void) {
    pid_t pid = [[NSRunningApplication runningApplicationsWithBundleIdentifier:@"com.apple.dock"] firstObject].processIdentifier;
    NSMutableArray *m = [NSMutableArray array];
    for (id l in axv((__bridge AXUIElementRef)CFBridgingRelease(AXUIElementCreateApplication(pid)), kAXChildrenAttribute))
        [m addObjectsFromArray:axv((__bridge AXUIElementRef)l, kAXChildrenAttribute) ?: @[]];
    return m;
}
static NSString *itemname(id it) {
    BOOL open = [axv((__bridge AXUIElementRef)it, CFSTR("AXIsApplicationRunning")) boolValue];
    return [NSString stringWithFormat:@"%@ (%s)", axv((__bridge AXUIElementRef)it, kAXTitleAttribute) ?: @"?", open ? "abierta" : "cerrada"];
}
static NSString *iconat(CGFloat x) {
    for (id it in dockitems()) {
        CGPoint p = {0}; CGSize s = {0};
        id a = axv((__bridge AXUIElementRef)it, kAXPositionAttribute), b = axv((__bridge AXUIElementRef)it, kAXSizeAttribute);
        if (!a || !b) continue;
        AXValueGetValue((__bridge AXValueRef)a, kAXValueCGPointType, &p); AXValueGetValue((__bridge AXValueRef)b, kAXValueCGSizeType, &s);
        if (x >= p.x && x < p.x + s.width) return itemname(it);
    }
    return @"?";
}

static void savepng(CGRect r, NSString *path) {       /* r in screen points; the stream is at point size */
    if (!latest) return;
    CVPixelBufferLockBaseAddress(latest, kCVPixelBufferLock_ReadOnly);
    CGColorSpaceRef cs = CGColorSpaceCreateDeviceRGB();
    CGContextRef c = CGBitmapContextCreate(CVPixelBufferGetBaseAddress(latest), CVPixelBufferGetWidth(latest), CVPixelBufferGetHeight(latest), 8,
        CVPixelBufferGetBytesPerRow(latest), cs, kCGImageAlphaNoneSkipFirst | kCGBitmapByteOrder32Little);
    CGImageRef all = CGBitmapContextCreateImage(c), part = CGImageCreateWithImageInRect(all, r);
    if (part) [[[[NSBitmapImageRep alloc] initWithCGImage:part] representationUsingType:NSBitmapImageFileTypePNG properties:@{}]
        writeToFile:path atomically:YES];
    CGImageRelease(part); CGImageRelease(all); CGContextRelease(c); CGColorSpaceRelease(cs);
    CVPixelBufferUnlockBaseAddress(latest, kCVPixelBufferLock_ReadOnly);
}

static int pressed(void) {
    CGEventSourceStateID s = kCGEventSourceStateCombinedSessionState;
    return CGEventSourceButtonState(s, kCGMouseButtonRight) ||
           (CGEventSourceButtonState(s, kCGMouseButtonLeft) && (CGEventSourceFlagsState(s) & kCGEventFlagMaskControl));
}

/* one click being measured */
static uint64_t t0, twin;
static CGRect wrect;
static NSDictionary *before;
static NSString *name;
static CGFloat atx;
static int active, n, H;
static double worst, best = 1e9;

static void begin_click(dispatch_queue_t q, uint64_t click, CGFloat x, NSString *who) {
    before = menus(); t0 = click; twin = 0; wrect = CGRectNull; atx = x; name = who; active = 1;
    dispatch_sync(q, ^{ memcpy(base, cur, (size_t)gw * gh); nkept = 0; recording = 1; });
}
static void end_click(dispatch_queue_t q, NSString *dir) {
    if (!active) return;
    active = 0; n++;
    if (!name) name = iconat(atx);
    __block double first = -1, full = -1; __block float part = 0;
    CGRect r = CGRectIsNull(wrect) ? CGRectMake(atx - 180, H - 600, 360, 520) : wrect;
    dispatch_sync(q, ^{
        recording = 0;
        int x0 = MAX(0, (int)r.origin.x / STEP), x1 = MIN(gw, (int)CGRectGetMaxX(r) / STEP);
        int y0i = MAX(0, (int)r.origin.y / STEP), y1i = MIN(gh, (int)CGRectGetMaxY(r) / STEP);
        const uint8_t *prev = base;
        for (int k = 0; k < nkept; k++) {
            if (kt[k] <= t0) { prev = kept[k]; continue; }
            int from_base = 0, from_prev = 0, m = 0;
            for (int y = y0i; y < y1i; y++)
                for (int x = x0; x < x1; x++) {
                    m++;
                    from_base += abs(kept[k][y * gw + x] - base[y * gw + x]) > 8;
                    from_prev += abs(kept[k][y * gw + x] - prev[y * gw + x]) > 8;
                }
            prev = kept[k];
            if (!m) continue;
            if (from_base * 100.0f / m > part) part = from_base * 100.0f / m;
            if (first < 0 && from_base * 100 > m * 2) first = full = ms(t0, kt[k]);
            else if (first >= 0 && from_prev * 200 > m) full = ms(t0, kt[k]);
        }
        savepng(CGRectInset(r, -30, -30), [dir stringByAppendingPathComponent:[NSString stringWithFormat:@"clic-%02d.png", n]]);
    });
    printf("clic %2d x=%4.0f %-32s", n, atx, name.UTF8String);
    if (twin) printf(" ventana %5.0f ms (%.0fx%.0f)", ms(t0, twin), wrect.size.width, wrect.size.height);
    else printf(" SIN ventana de menú     ");
    if (first >= 0) printf(" · píxeles %5.0f ms, último cambio %5.0f ms", first, full);
    else printf(" · píxeles: sin cambio");
    printf(" (%2.0f %% cambiado)%s\n", part, before.count ? " · había un menú abierto" : "");
    double v = twin ? ms(t0, twin) : 8000; worst = MAX(worst, v); best = MIN(best, v);
}
static uint64_t next_t; static CGPoint next_at;       /* a right click waiting to be measured */
static void click_here(void) {
    next_t = mach_absolute_time();
    CGEventRef ev = CGEventCreate(NULL); next_at = CGEventGetLocation(ev); CFRelease(ev);
}
/* polls the window list until the menu is there and had 900 ms, 8 s passed, or (with watch) another click came */
static void follow(int *was, int watch) {
    while (active && ms(t0, mach_absolute_time()) < 8000) {
        usleep(3000);
        if (!twin) {
            NSDictionary *now = menus();
            for (NSNumber *k in now) if (!before[k]) { twin = mach_absolute_time(); wrect = [now[k] rectValue]; break; }
        } else if (ms(twin, mach_absolute_time()) > 900) return;
        if (watch) { int p = pressed(); if (p && !*was) { *was = p; click_here(); return; } *was = p; }
    }
}

int main(int argc, char **argv) {
    @autoreleasepool {
        setvbuf(stdout, NULL, _IOLBF, 0);
        [NSApplication sharedApplication];
        mach_timebase_info(&tb);
        NSString *dir = argc > 1 && strcmp(argv[1], "--auto") ? @(argv[1]) : NSTemporaryDirectory();
        [[NSFileManager defaultManager] createDirectoryAtPath:dir withIntermediateDirectories:YES attributes:nil error:NULL];
        int autoat = 0;
        for (int i = 1; i < argc; i++) if (!strcmp(argv[i], "--auto")) autoat = i + 1;
        if (!CGPreflightScreenCaptureAccess()) {
            CGRequestScreenCaptureAccess();
            puts("Falta permiso: Ajustes > Privacidad y seguridad > Grabación de pantalla > activa Terminal y repite.");
            return 2;
        }
        dispatch_semaphore_t sem = dispatch_semaphore_create(0);
        __block SCDisplay *display = nil;
        [SCShareableContent getShareableContentWithCompletionHandler:^(SCShareableContent *c, NSError *e) {
            for (SCDisplay *x in c.displays) if (x.displayID == CGMainDisplayID()) display = x;
            dispatch_semaphore_signal(sem);
        }];
        dispatch_semaphore_wait(sem, dispatch_time(DISPATCH_TIME_NOW, 10 * NSEC_PER_SEC));
        if (!display) { puts("sin pantalla que capturar"); return 1; }
        int W = (int)display.width; H = (int)display.height;
        gw = W / STEP; gh = H / STEP;
        cur = calloc((size_t)gw * gh, 1); base = calloc((size_t)gw * gh, 1);
        for (int i = 0; i < KEEP; i++) kept[i] = malloc((size_t)gw * gh);
        SCStreamConfiguration *cfg = [SCStreamConfiguration new];
        cfg.width = W; cfg.height = H; cfg.pixelFormat = kCVPixelFormatType_32BGRA;
        cfg.minimumFrameInterval = CMTimeMake(1, 120); cfg.showsCursor = NO; cfg.queueDepth = 5;
        Watch *watch = [Watch new];
        dispatch_queue_t q = dispatch_queue_create("menu_visto", DISPATCH_QUEUE_SERIAL);
        SCStream *stream = [[SCStream alloc] initWithFilter:[[SCContentFilter alloc] initWithDisplay:display excludingWindows:@[]]
                                              configuration:cfg delegate:watch];
        NSError *err = nil;
        if (![stream addStreamOutput:watch type:SCStreamOutputTypeScreen sampleHandlerQueue:q error:&err]) {
            printf("captura: %s\n", err.localizedDescription.UTF8String); return 1;
        }
        __block NSError *start = nil;
        [stream startCaptureWithCompletionHandler:^(NSError *e) { start = e; dispatch_semaphore_signal(sem); }];
        dispatch_semaphore_wait(sem, dispatch_time(DISPATCH_TIME_NOW, 10 * NSEC_PER_SEC));
        if (start) { printf("captura: %s\n", start.localizedDescription.UTF8String); return 1; }

        int was = pressed();
        for (int i = 0; i < 100 && !have; i++) usleep(20000);
        if (autoat) {
            for (int i = autoat; i < argc; i++) {
                id it = nil;
                for (id x in dockitems()) if ([axv((__bridge AXUIElementRef)x, kAXTitleAttribute) isEqual:@(argv[i])]) it = x;
                if (!it) { printf("%s: sin icono\n", argv[i]); continue; }
                CGPoint p = {0}; CGSize sz = {0};
                AXValueGetValue((__bridge AXValueRef)axv((__bridge AXUIElementRef)it, kAXPositionAttribute), kAXValueCGPointType, &p);
                AXValueGetValue((__bridge AXValueRef)axv((__bridge AXUIElementRef)it, kAXSizeAttribute), kAXValueCGSizeType, &sz);
                NSString *who = itemname(it);
                begin_click(q, mach_absolute_time(), p.x + sz.width / 2, who);
                dispatch_async(dispatch_get_global_queue(0, 0), ^{ AXUIElementPerformAction((__bridge AXUIElementRef)it, kAXShowMenuAction); });
                follow(&was, 0);
                end_click(q, dir);
                for (id c in axv((__bridge AXUIElementRef)it, kAXChildrenAttribute)) AXUIElementPerformAction((__bridge AXUIElementRef)c, kAXCancelAction);
                usleep(700000);
            }
        } else {
            printf("Haz clic derecho en iconos del Dock (abiertos y cerrados), mira el menú y pulsa Esc.\n"
                   "Luego espera 1 minuto sin tocar el Dock y repite con uno. Termina a los %d clics o %d s.\n\n", CLICKS, SECONDS);
            uint64_t begin = mach_absolute_time();
            while (n < CLICKS && ms(begin, mach_absolute_time()) < SECONDS * 1000.0) {
                usleep(2000);
                int now = pressed();
                if (now && !was) click_here();
                was = now;
                if (!next_t) continue;
                uint64_t click = next_t; CGPoint at = next_at; next_t = 0;
                if (at.y < H - 110 || at.x < 0 || at.x >= gw * STEP) continue;   /* not on the Dock */
                begin_click(q, click, at.x, nil);
                follow(&was, 1);                          /* a click during this one ends it and is measured next */
                end_click(q, dir);
            }
        }
        if (n) printf("\nRESUMEN: %d menús, ventana entre %.0f y %.0f ms. Capturas en %s\n", n, best, worst, dir.UTF8String);
        else puts("\nRESUMEN: ningún clic derecho sobre el Dock");
    }
    return 0;
}
