/* SPDX-License-Identifier: GPL-3.0-only */
/* CPU-only method census: load NVGMetal's Mach-O, not an accelerator/device.
 * A missing SPI on an independently implemented buffer class must fail this gate.
 * Presence is not proof that tiled texture creation is supported. */
#import <Foundation/Foundation.h>
#import <objc/runtime.h>
#include <stdio.h>
#include <string.h>

int main(int argc, const char *argv[])
{
    @autoreleasepool {
        if (argc != 2) {
            fprintf(stderr, "usage: %s NVGMetal.bundle\n", argv[0]); return 2;
        }
        NSBundle *bundle = [NSBundle bundleWithPath:@(argv[1])];
        NSError *err = nil;
        if (!bundle || ![bundle loadAndReturnError:&err]) {
            fprintf(stderr, "BUFFER_SPI FAIL bundle: %s\n", err.localizedDescription.UTF8String ?: "not found");
            return 1;
        }
        const char *classes[] = {"NVGMTLBuffer", "NVGMTLNoCopyBuffer", "NVGMTLHeapBuffer", "NVGMTLSurfaceBuffer"};
        struct { const char *name; unsigned nargs; } methods[] = {
            {"newTextureWithDescriptor:offset:bytesPerRow:", 5},
            {"newLinearTextureWithDescriptor:offset:bytesPerRow:bytesPerImage:", 6},
            {"newTiledTextureWithDescriptor:offset:bytesPerRow:", 5}
        };
        unsigned pass = 0, total = 0;
        for (unsigned i = 0; i < sizeof classes / sizeof *classes; i++) {
            Class c = objc_getClass(classes[i]);
            for (unsigned j = 0; j < sizeof methods / sizeof *methods; j++) {
                Method m = c ? class_getInstanceMethod(c, sel_registerName(methods[j].name)) : NULL;
                char type[16] = {0};
                if (m) method_getReturnType(m, type, sizeof type);
                int ok = m && type[0] == '@' && method_getNumberOfArguments(m) == methods[j].nargs;
                total++; pass += ok;
                printf("%s %s %s\n", ok ? "PASS" : "FAIL", classes[i], methods[j].name);
            }
        }
        Method standin = class_getInstanceMethod(objc_getClass("NVGMTLBuffer"),
            sel_registerName("initStandinWithDevice:bytesNoCopy:length:deallocator:"));
        char standin_type[16] = {0};
        if (standin) method_getReturnType(standin, standin_type, sizeof standin_type);
        int standin_ok = standin && standin_type[0] == '@' && method_getNumberOfArguments(standin) == 6;
        total++; pass += standin_ok;
        printf("%s NVGMTLBuffer initStandinWithDevice:bytesNoCopy:length:deallocator:\n", standin_ok ? "PASS" : "FAIL");
        printf("BUFFER_SPI %s %u/%u (selector ABI only; no GPU or tiled layout validation)\n",
               pass == total ? "PASS" : "FAIL", pass, total);
        return pass == total ? 0 : 1;
    }
}
