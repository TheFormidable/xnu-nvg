// icon OUTDIR APP.app ... : render each app's icon in this process (no iconservicesagent, no cache) to PNG
#import <AppKit/AppKit.h>
#import <objc/message.h>
int main(int argc, char **argv) { @autoreleasepool {
    [[NSBundle bundleWithPath:@"/System/Library/PrivateFrameworks/IconServices.framework"] load];
    for (int i = 2; i < argc; i++) {
        NSString *bid = [NSBundle bundleWithPath:@(argv[i])].bundleIdentifier;
        id icon = ((id (*)(id, SEL, id))objc_msgSend)([NSClassFromString(@"ISBundleIdentifierIcon") alloc], NSSelectorFromString(@"initWithBundleIdentifier:"), bid);
        id desc = ((id (*)(id, SEL, CGSize, double))objc_msgSend)([NSClassFromString(@"ISImageDescriptor") alloc], NSSelectorFromString(@"initWithSize:scale:"), CGSizeMake(256, 256), 2.0);
        id req = [NSClassFromString(@"ISGenerationRequest") new];
        [req setValue:icon forKey:@"icon"]; [req setValue:desc forKey:@"imageDescriptor"];
        id img = ((id (*)(id, SEL))objc_msgSend)(req, NSSelectorFromString(@"generateImage"));
        CGImageRef cg = img ? ((CGImageRef (*)(id, SEL))objc_msgSend)(img, NSSelectorFromString(@"CGImage")) : NULL;
        NSString *out = [NSString stringWithFormat:@"%s/%@.png", argv[1], bid];
        if (cg) [[[[NSBitmapImageRep alloc] initWithCGImage:cg] representationUsingType:NSBitmapImageFileTypePNG properties:@{}] writeToFile:out atomically:YES];
        printf("%s %s %zux%zu\n", bid.UTF8String, cg ? "OK" : "SIN IMAGEN", cg ? CGImageGetWidth(cg) : 0, cg ? CGImageGetHeight(cg) : 0);
    }
}}
