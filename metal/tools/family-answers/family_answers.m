/* SPDX-License-Identifier: GPL-3.0-only
 *
 * Family answers (NVGMetal spec, spi-census.md §3c): what Apple's own _MTLDeviceFeatureQueries answers about the
 * installed Metal device. The SPI census saw Metal ask 217 distinct familySupports* questions while creating the
 * device, but libobjc's message log does not record return values. This tool asks the same questions again, outside
 * any app, and prints the answers as JSON, together with what the device says through the public API.
 *
 * It only reads. It creates no queue, buffer, texture or pipeline and submits nothing to the GPU. It never calls
 * -validate. It refuses to run as root.
 *
 *   xcrun clang -arch x86_64 -fobjc-arc -O2 -Wall -Wextra -Werror family_answers.m -framework Metal \
 *       -framework Foundation -framework IOKit -o family_answers
 *   ./family_answers > family-answers.json
 *
 * --plugin PATH asks a development NVMTLDriver instead of the installed one, the way MetalTest's --nvmtl-plugin does:
 * dlopen of that NVMTLDriver (inside its .bundle) and NVMTLDevice over the NVAccel service, so MTLCreateSystemDefaultDevice
 * is never called and the installed plugin does not enter the process. The plugin's switches (NVMTL_PROCESS_ENV=1,
 * NVMTL_BACKEND, ...) go in the environment at exec time.
 *
 * Where the answers come from, in this order:
 *   1. the device's own _MTLDeviceFeatureQueries object, if an ivar of the device holds one ("source": "device-ivar");
 *   2. otherwise a new one made with -initWithDevice:, as Metal does in -initFeatureQueries ("source": "new-instance").
 * Every zero-argument method of the class whose name starts with "familySupports" and that returns an integer or BOOL
 * is asked; anything else is listed with its type encoding and not called. */
#import <Foundation/Foundation.h>
#import <IOKit/IOKitLib.h>
#import <Metal/Metal.h>
#import <objc/message.h>
#import <objc/runtime.h>
#include <dlfcn.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

static id feature_object_from_ivar(id device, Class fq) {
    for (Class c = object_getClass(device); c; c = class_getSuperclass(c)) {
        unsigned n = 0;
        Ivar *ivars = class_copyIvarList(c, &n);
        for (unsigned i = 0; i < n; i++) {
            const char *type = ivar_getTypeEncoding(ivars[i]);
            if (!type || type[0] != '@') continue;
            id v = object_getIvar(device, ivars[i]);
            if (v && [v isKindOfClass:fq]) { free(ivars); return v; }
        }
        free(ivars);
    }
    return nil;
}

static NSNumber *call_integer(id obj, SEL sel, char ret) {
    switch (ret) {
    case 'B': return @(((BOOL (*)(id, SEL))objc_msgSend)(obj, sel) ? 1 : 0);
    case 'c': case 'C': return @((long long)((signed char (*)(id, SEL))objc_msgSend)(obj, sel));
    case 's': case 'S': return @((long long)((short (*)(id, SEL))objc_msgSend)(obj, sel));
    case 'i': case 'I': return @((long long)((int (*)(id, SEL))objc_msgSend)(obj, sel));
    case 'l': case 'L': case 'q': case 'Q': return @(((long long (*)(id, SEL))objc_msgSend)(obj, sel));
    default: return nil;
    }
}

/* As MetalTest's loadPluginDevice (provenance.mm). */
static id<MTLDevice> load_plugin_device(const char *path) {
    if (objc_lookUpClass("NVMTLDevice")) {
        fprintf(stderr, "family_answers: --plugin: an NVIDIA Metal plugin is already loaded in the process\n");
        return nil;
    }
    if (!dlopen(path, RTLD_NOW | RTLD_LOCAL)) {
        fprintf(stderr, "family_answers: --plugin: dlopen %s: %s\n", path, dlerror());
        return nil;
    }
    Class cls = objc_lookUpClass("NVMTLDevice");
    io_service_t svc = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching("NVAccel"));
    SEL ini = sel_registerName("initWithAcceleratorPort:");
    id d = (cls && svc) ? ((id (*)(id, SEL, mach_port_t))objc_msgSend)([cls alloc], ini, svc) : nil;
    if (svc) IOObjectRelease(svc);
    if (!d) fprintf(stderr, "family_answers: --plugin: the plugin %s made no device (see its log)\n", path);
    return (id<MTLDevice>)d;
}

int main(int argc, const char **argv) {
    @autoreleasepool {
        if (geteuid() == 0) { fprintf(stderr, "family_answers: refusing to run as root\n"); return 2; }
        const char *plugin = NULL;
        if (argc == 3 && !strcmp(argv[1], "--plugin")) plugin = argv[2];
        else if (argc != 1) { fprintf(stderr, "usage: family_answers [--plugin PATH/NVMTLDriver]\n"); return 2; }
        id<MTLDevice> device = plugin ? load_plugin_device(plugin) : MTLCreateSystemDefaultDevice();
        if (!device) { fprintf(stderr, "family_answers: no Metal device\n"); return 1; }
        NSMutableDictionary *out = [NSMutableDictionary dictionary];
        out[@"schema"] = @1;
        out[@"device"] = @{ @"class": NSStringFromClass([(id)device class]), @"name": device.name,
                            @"registryID": @(device.registryID), @"os": NSProcessInfo.processInfo.operatingSystemVersionString,
                            @"plugin": plugin ? @(plugin) : @"installed" };

        /* Public answers, the ones apps see. */
        NSMutableDictionary *pub = [NSMutableDictionary dictionary];
        const struct { const char *name; NSInteger value; } families[] = {
            { "Apple1", 1001 }, { "Apple2", 1002 }, { "Apple3", 1003 }, { "Apple4", 1004 }, { "Apple5", 1005 },
            { "Apple6", 1006 }, { "Apple7", 1007 }, { "Apple8", 1008 }, { "Apple9", 1009 }, { "Apple10", 1010 },
            { "Mac1", 2001 }, { "Mac2", 2002 }, { "Common1", 3001 }, { "Common2", 3002 }, { "Common3", 3003 },
            { "MacCatalyst1", 4001 }, { "MacCatalyst2", 4002 }, { "Metal3", 5001 }, { "Metal4", 5002 } };
        for (size_t i = 0; i < sizeof families / sizeof families[0]; i++)
            pub[[NSString stringWithFormat:@"supportsFamily:%s", families[i].name]] =
                @([device supportsFamily:(MTLGPUFamily)families[i].value] ? 1 : 0);
        const char *props[] = { "supportsRaytracing", "supportsFunctionPointers", "supportsDynamicLibraries",
            "supportsRenderDynamicLibraries", "supportsFunctionPointersFromRender", "supportsRaytracingFromRender",
            "supportsPrimitiveMotionBlur", "supports32BitFloatFiltering", "supports32BitMSAA",
            "supportsBCTextureCompression", "supportsQueryTextureLOD", "supportsPullModelInterpolation",
            "supportsShaderBarycentricCoordinates", "areProgrammableSamplePositionsSupported",
            "areRasterOrderGroupsSupported", "readWriteTextureSupport", "argumentBuffersSupport", "hasUnifiedMemory",
            "isLowPower", "isHeadless", "isRemovable", "maxThreadgroupMemoryLength", "maxArgumentBufferSamplerCount",
            "sparseTileSizeInBytes", "recommendedMaxWorkingSetSize", "maxBufferLength", "location" };
        for (size_t i = 0; i < sizeof props / sizeof props[0]; i++) {
            SEL sel = sel_registerName(props[i]);
            Method m = class_getInstanceMethod(object_getClass(device), sel);
            if (!m) { pub[@(props[i])] = @"absent"; continue; }
            char ret[16] = { 0 };
            method_getReturnType(m, ret, sizeof ret);
            NSNumber *v = method_getNumberOfArguments(m) == 2 ? call_integer(device, sel, ret[0]) : nil;
            pub[@(props[i])] = v ? v : [NSString stringWithFormat:@"not called (%s)", ret];
        }
        out[@"public"] = pub;

        /* Apple's own family answers. */
        Class fq = objc_getClass("_MTLDeviceFeatureQueries");
        if (!fq) {
            out[@"family"] = @{ @"error": @"_MTLDeviceFeatureQueries not found" };
        } else {
            id obj = feature_object_from_ivar((id)device, fq);
            NSString *source = @"device-ivar";
            if (!obj) {
                SEL init = sel_registerName("initWithDevice:");
                id raw = ((id (*)(id, SEL))objc_msgSend)((id)fq, sel_registerName("alloc"));
                obj = [raw respondsToSelector:init] ? ((id (*)(id, SEL, id))objc_msgSend)(raw, init, device) : nil;
                source = @"new-instance";
            }
            NSMutableDictionary *answers = [NSMutableDictionary dictionary], *skipped = [NSMutableDictionary dictionary];
            if (obj) {
                unsigned n = 0;
                Method *methods = class_copyMethodList(fq, &n);
                for (unsigned i = 0; i < n; i++) {
                    const char *name = sel_getName(method_getName(methods[i]));
                    if (strncmp(name, "familySupports", 14)) continue;
                    char ret[16] = { 0 };
                    method_getReturnType(methods[i], ret, sizeof ret);
                    NSNumber *v = method_getNumberOfArguments(methods[i]) == 2 ? call_integer(obj, method_getName(methods[i]), ret[0]) : nil;
                    if (v) answers[@(name)] = v;
                    else skipped[@(name)] = @(method_getTypeEncoding(methods[i]) ?: "?");
                }
                free(methods);
            }
            out[@"family"] = @{ @"source": obj ? source : @"none", @"answers": answers, @"not_called": skipped };
        }
        NSError *err = nil;
        NSData *json = [NSJSONSerialization dataWithJSONObject:out options:NSJSONWritingPrettyPrinted | NSJSONWritingSortedKeys error:&err];
        if (!json) { fprintf(stderr, "family_answers: %s\n", err.localizedDescription.UTF8String); return 1; }
        fwrite(json.bytes, 1, json.length, stdout);
        fputc('\n', stdout);
        fprintf(stderr, "FAMILY_ANSWERS device=%s source=%s answers=%lu\n", device.name.UTF8String,
                [out[@"family"][@"source"] UTF8String] ?: "-", (unsigned long)[out[@"family"][@"answers"] count]);
    }
    return 0;
}
