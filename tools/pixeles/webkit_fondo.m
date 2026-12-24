// Black page background in WKWebView apps (Strata, 23-dic): a window like it, a light page background under translucent
// layers. Build: clang -fobjc-arc -framework Cocoa -framework WebKit webkit_fondo.m -o webkit_fondo. Run it, look at the
// window (system screenshot); it quits by itself after the seconds given (default 30).
#import <Cocoa/Cocoa.h>
#import <WebKit/WebKit.h>

int main(int argc, char **argv)
{
    @autoreleasepool {
        [NSApplication sharedApplication];
        [NSApp setActivationPolicy:NSApplicationActivationPolicyRegular];
        NSWindow *w = [[NSWindow alloc] initWithContentRect:NSMakeRect(240, 60, 1440, 920)
                                                  styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable |
                                                            NSWindowStyleMaskResizable
                                                    backing:NSBackingStoreBuffered
                                                      defer:NO];
        w.title = @"webkit_fondo";
        WKWebView *v = [[WKWebView alloc] initWithFrame:w.contentView.bounds];
        v.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
        [w.contentView addSubview:v];
        [v loadHTMLString:@"<body style='margin:0;background:#f4f6f8;height:100vh;overflow:hidden'>"
                           "<aside style='position:fixed;inset:0 auto 0 0;width:240px;background:#e9eef5'>barra</aside>"
                           "<header style='position:fixed;top:12px;left:252px;right:12px;height:56px;border-radius:14px;"
                           "background:rgba(255,255,255,.65);backdrop-filter:blur(20px)'>cabecera</header>"
                           "<div style='position:fixed;bottom:24px;left:452px;right:212px;height:108px;border-radius:14px;"
                           "background:rgba(255,255,255,.65);backdrop-filter:blur(20px)'>caja de texto</div></body>"
                  baseURL:nil];
        [w makeKeyAndOrderFront:nil];
        [NSApp activateIgnoringOtherApps:YES];
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t) ((argc > 1 ? atoi(argv[1]) : 30) * NSEC_PER_SEC)),
                       dispatch_get_main_queue(), ^{ exit(0); });
        [NSApp run];
    }
    return 0;
}
