// SPDX-License-Identifier: GPL-3.0-only
// tools/pruebas/menu_visto.m (menu_dock.sh): time from a right click on a Dock icon to the menu seen on screen.
// Read only: it watches the mouse buttons and the composed screen (ScreenCaptureKit); the person does the clicks.
// Needs Screen Recording for the program that launches it (Terminal). Dock at the bottom, no video playing.
#import <AppKit/AppKit.h>
#import <CoreMedia/CoreMedia.h>
#import <ScreenCaptureKit/ScreenCaptureKit.h>
#include <libproc.h>
#include <mach/mach_time.h>

#define STEP 4            /* one pixel in STEP x STEP is compared */
#define CLICKS 8
#define SECONDS 240
static int gw, gh;                                    /* grid size */
static uint8_t *last, *base;                          /* green channel of the latest frame / of the frame at the click */
static int have, measuring, rx0, rx1, ry0, ry1;           /* region above the clicked icon, in grid cells */
static uint64_t t0, tfirst, tlast;                    /* mach time: click, menu first seen, last change */
static mach_timebase_info_data_t tb;
static double ms(uint64_t a, uint64_t b) { return (double)(b - a) * tb.numer / tb.denom / 1e6; }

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
    uint64_t t = [d[SCStreamFrameInfoDisplayTime] unsignedLongLongValue];
    CVPixelBufferLockBaseAddress(pb, kCVPixelBufferLock_ReadOnly);
    const uint8_t *p = CVPixelBufferGetBaseAddress(pb);
    size_t bpr = CVPixelBufferGetBytesPerRow(pb);
    int from_base = 0, from_last = 0, n = 0;
    for (int y = 0; y < gh; y++)
        for (int x = 0; x < gw; x++) {
            uint8_t v = p[(size_t)y * STEP * bpr + (size_t)x * STEP * 4 + 1];
            if (measuring && x >= rx0 && x < rx1 && y >= ry0 && y < ry1) {
                n++;
                from_base += abs(v - base[y * gw + x]) > 12;
                from_last += abs(v - last[y * gw + x]) > 12;
            }
            last[y * gw + x] = v;
        }
    CVPixelBufferUnlockBaseAddress(pb, kCVPixelBufferLock_ReadOnly);
    have = 1;
    if (measuring && n && t > t0) {
        if (!tfirst && from_base * 100 > n * 3) tfirst = tlast = t;          /* 3 % of the region: the menu */
        else if (tfirst && from_last * 200 > n) tlast = t;                   /* 0.5 %: still changing */
    }
}
@end

static NSMutableDictionary<NSNumber *, NSString *> *dockprocs(void) {
    static pid_t pids[8192];
    int n = proc_listallpids(pids, sizeof pids);
    NSMutableDictionary *m = [NSMutableDictionary dictionary];
    for (int i = 0; i < n; i++) {
        char name[64] = "";
        proc_name(pids[i], name, sizeof name);
        if (!strcmp(name, "Dock") || !strcmp(name, "DockHelper") || !strncmp(name, "com.apple.dock", 14))
            m[@(pids[i])] = @(name);
    }
    return m;
}

static int pressed(void) {
    CGEventSourceStateID s = kCGEventSourceStateCombinedSessionState;
    return CGEventSourceButtonState(s, kCGMouseButtonRight) ||
           (CGEventSourceButtonState(s, kCGMouseButtonLeft) && (CGEventSourceFlagsState(s) & kCGEventFlagMaskControl));
}

int main(void) {
    @autoreleasepool {
        setvbuf(stdout, NULL, _IOLBF, 0);
        [NSApplication sharedApplication];
        mach_timebase_info(&tb);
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
        int W = (int)display.width, H = (int)display.height;
        gw = W / STEP; gh = H / STEP;
        last = calloc((size_t)gw * gh, 1); base = calloc((size_t)gw * gh, 1);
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

        printf("Haz clic derecho en iconos ABIERTOS del Dock (Ajustes, Brave, Claude, Terminal), mira el menú y pulsa Esc.\n"
               "Luego espera 1 minuto sin tocar el Dock y repite con uno. Termina a los %d clics o %d s.\n\n", CLICKS, SECONDS);
        double seen_ms[CLICKS]; int got = 0, was = pressed();
        uint64_t begin = mach_absolute_time(), prev = 0;
        while (got < CLICKS && ms(begin, mach_absolute_time()) < SECONDS * 1000.0) {
            usleep(2000);
            int now = pressed();
            if (!now || was) { was = now; continue; }
            was = now;
            uint64_t click = mach_absolute_time();
            CGEventRef ev = CGEventCreate(NULL);
            CGPoint at = CGEventGetLocation(ev);
            CFRelease(ev);
            if (at.y < H - 110 || at.x < 0 || at.x >= W) continue;            /* not on the Dock */
            dispatch_sync(q, ^{
                if (!have) return;
                memcpy(base, last, (size_t)gw * gh);
                rx0 = MAX(0, ((int)at.x - 180) / STEP); rx1 = MIN(gw, ((int)at.x + 180) / STEP);
                ry0 = MAX(0, (H - 600) / STEP); ry1 = (H - 140) / STEP;          /* above the icon's name tag */
                t0 = click; tfirst = tlast = 0; measuring = 1;
            });
            if (!measuring) continue;
            NSDictionary *before = dockprocs();
            __block int done = 0;
            while (!done) {
                usleep(20000);
                dispatch_sync(q, ^{
                    uint64_t t = mach_absolute_time();
                    done = (tfirst && t > tlast && ms(tlast, t) > 600) || ms(t0, t) > 8000;
                    if (done) measuring = 0;
                });
            }
            NSMutableString *fresh = [NSMutableString string];
            NSDictionary *after = dockprocs();
            for (NSNumber *pid in after) if (!before[pid]) [fresh appendFormat:@" %@(%@)", after[pid], pid];
            printf("clic %d en x=%4.0f  %s", got + 1, at.x, prev ? "" : "(primero)  ");
            if (prev) printf("(%3.0f s desde el anterior)  ", ms(prev, click) / 1000);
            if (tfirst) printf("menú visible %5.0f ms, completo %5.0f ms", ms(t0, tfirst), ms(t0, tlast));
            else printf("menú NO visto en 8 s");
            printf("  procesos nuevos:%s\n", fresh.length ? fresh.UTF8String : " ninguno");
            if (tfirst) seen_ms[got] = ms(t0, tfirst); else seen_ms[got] = 8000;
            got++; prev = click; was = pressed();
        }
        double worst = 0, best = 1e9;
        for (int i = 0; i < got; i++) { worst = MAX(worst, seen_ms[i]); best = MIN(best, seen_ms[i]); }
        if (got) printf("\nRESUMEN: %d clics, visible entre %.0f y %.0f ms\n", got, best, worst);
        else puts("\nRESUMEN: ningún clic derecho sobre el Dock");
    }
    return 0;
}
