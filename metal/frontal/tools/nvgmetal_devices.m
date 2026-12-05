/* SPDX-License-Identifier: Apache-2.0 */
/* nvgmetal_devices [--copy-first | --runtime-only] [--runtime PATH]: how the system's Metal hands out the INSTALLED
 * NVGMetal (MetalPluginName on the accelerator, F4), the way WindowServer and AppKit reach it, not by bundle path.
 * The 19th K1: WindowServer and NotificationCenter got "ICD interface negotiation failed" (-1000); SecurityAgent and
 * TextInputMenuAgent got a device, then aborted with MTLReleaseAssertionFailure in MTLAddDevice <- MTLIOAccelService
 * initWithAcceleratorPort <- MTLRegisterDevices <- MTLCopyAllDevices <- NSCGSWindow createContext. The other probes
 * only ever made the device by hand.
 *   default        MTLCreateSystemDefaultDevice, then MTLCopyAllDevices twice, then MTLCopyAllDevicesWithObserver
 *   --copy-first   the same calls in the opposite order (a separate process: Metal registers its devices once)
 *   --runtime-only no Metal: opens NVGMetal's runtime (libnvg_vulkan.dylib) itself and prints nvg_runtime_open's whole
 *                  error, which NVGMTLDevice cuts at 256 bytes in its log line
 *   --runtime PATH the runtime to open (default: the installed bundle's Contents/MacOS/libnvg_vulkan.dylib)
 * Each step prints, before it starts and with stdout unbuffered (an abort inside Metal shows which step it was), how
 * many devices there are and for each its class, registryID, pointer and name, and which entries repeat a device by
 * pointer or by registryID, in the same list or in an earlier step. NVGMetal's own log lines ("NVGMetal: ...", syslog)
 * also go to stderr: openlog(LOG_PERROR) before any device. Also prints the process's code-signing flags (hardened
 * runtime, library validation: for the ad hoc + runtime variant that stands in for WindowServer) and the accelerator
 * services with a MetalPluginName. Public Metal, IOKit and libc only; nothing is installed or changed. */
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#include <IOKit/IOKitLib.h>
#include <dlfcn.h>
#include <errno.h>
#include <syslog.h>
#include <unistd.h>
#include <stdio.h>
#include <string.h>
#include "nvg_api.h"
#include "nvg_binding_abi.h"

extern int csops(pid_t pid, unsigned int ops, void *useraddr, size_t usersize);   /* libsystem_kernel */

static int fails;
static void check(int ok, NSString *what)
{
    printf("%s %s\n", ok ? "PASS" : "FAIL", what.UTF8String);
    if (!ok) fails++;
}

static void codesign_flags(void)
{
    uint32_t f = 0;
    if (csops(getpid(), 0 /* CS_OPS_STATUS */, &f, sizeof f)) { printf("codesign: csops failed: %s\n", strerror(errno)); return; }
    printf("codesign: flags 0x%08x%s%s%s%s%s%s\n", f, (f & 0x1) ? " valid" : "", (f & 0x2) ? " adhoc" : "",
           (f & 0x10000) ? " runtime" : "", (f & 0x2000) ? " library-validation" : "", (f & 0x100) ? " hard" : "",
           (f & 0x4000000) ? " platform" : "");
}

static void accelerators(void)
{
    io_iterator_t it = 0;
    if (IOServiceGetMatchingServices(kIOMainPortDefault, IOServiceMatching("IOAccelerator"), &it) != KERN_SUCCESS) {
        printf("accelerators: IOServiceGetMatchingServices failed\n"); return;
    }
    io_service_t s; unsigned n = 0;
    while ((s = IOIteratorNext(it))) {
        io_name_t cls = ""; uint64_t rid = 0;
        IOObjectGetClass(s, cls); IORegistryEntryGetRegistryEntryID(s, &rid);
        CFTypeRef pn = IORegistryEntryCreateCFProperty(s, CFSTR("MetalPluginName"), kCFAllocatorDefault, 0);
        CFTypeRef pc = IORegistryEntryCreateCFProperty(s, CFSTR("MetalPluginClassName"), kCFAllocatorDefault, 0);
        printf("accelerator %u: %s registry id 0x%llx MetalPluginName %s MetalPluginClassName %s\n", n++, cls,
               (unsigned long long)rid, pn ? [[(__bridge id)pn description] UTF8String] : "(none)",
               pc ? [[(__bridge id)pc description] UTF8String] : "(none)");
        if (pn) CFRelease(pn);
        if (pc) CFRelease(pc);
        IOObjectRelease(s);
    }
    IOObjectRelease(it);
    if (!n) printf("accelerators: none\n");
}

/* every device seen so far, by pointer, with the step that first returned it */
static NSMutableArray *seen_dev;
static NSMutableArray<NSString *> *seen_where;

static void show(NSString *step, NSArray<id<MTLDevice>> *list)
{
    printf("%s: %lu device(s)\n", step.UTF8String, (unsigned long)list.count);
    Class nvg = NSClassFromString(@"NVGMTLDevice");
    for (NSUInteger i = 0; i < list.count; i++) {
        id<MTLDevice> d = list[i];
        NSString *rep = @"";
        for (NSUInteger j = 0; j < i; j++) {
            if (list[j] == d) rep = [rep stringByAppendingFormat:@" SAME POINTER as #%lu", (unsigned long)j];
            else if (list[j].registryID == d.registryID)
                rep = [rep stringByAppendingFormat:@" SAME registryID as #%lu (another object)", (unsigned long)j];
        }
        NSUInteger k = [seen_dev indexOfObjectIdenticalTo:d];
        if (k != NSNotFound) rep = [rep stringByAppendingFormat:@" (the object from %@)", seen_where[k]];
        else {
            for (NSUInteger j = 0; j < seen_dev.count; j++)
                if (((id<MTLDevice>)seen_dev[j]).registryID == d.registryID)
                    rep = [rep stringByAppendingFormat:@" NEW OBJECT for the registryID of %@", seen_where[j]];
            [seen_dev addObject:d];
            [seen_where addObject:[NSString stringWithFormat:@"%@ #%lu", step, (unsigned long)i]];
        }
        printf("  #%lu %s registryID 0x%llx %p \"%s\"%s%s\n", (unsigned long)i, NSStringFromClass([(id)d class]).UTF8String,
               (unsigned long long)d.registryID, (__bridge void *)d, d.name ? d.name.UTF8String : "(no name)",
               nvg && [(id)d isKindOfClass:nvg] ? " [NVGMetal]" : "", rep.UTF8String);
    }
    /* each list hands out a device once: a registryID twice in one list is the double registration MTLAddDevice asserts on */
    NSMutableSet *ids = [NSMutableSet set];
    BOOL dup = NO;
    for (id<MTLDevice> d in list) { NSNumber *n = @(d.registryID); if ([ids containsObject:n]) dup = YES; [ids addObject:n]; }
    check(!dup, [NSString stringWithFormat:@"%@: no registryID twice in the list", step]);
}

static void step_default(void)
{
    printf("step MTLCreateSystemDefaultDevice: starting\n");
    id<MTLDevice> d = MTLCreateSystemDefaultDevice();
    show(@"MTLCreateSystemDefaultDevice", d ? @[ d ] : @[]);
    check(d != nil, @"MTLCreateSystemDefaultDevice: a device");
}

static void step_copy(NSString *name)
{
    printf("step %s: starting\n", name.UTF8String);
    NSArray<id<MTLDevice>> *l = MTLCopyAllDevices();
    show(name, l);
    check(l.count > 0, [NSString stringWithFormat:@"%@: at least one device", name]);
}

static void step_observer(void)
{
    printf("step MTLCopyAllDevicesWithObserver: starting\n");
    id<NSObject> obs = nil;
    NSArray<id<MTLDevice>> *l = MTLCopyAllDevicesWithObserver(&obs, ^(id<MTLDevice> dev, MTLDeviceNotificationName n) {
        printf("observer: %s for %s registryID 0x%llx %p\n", n ? n.UTF8String : "(no name)", NSStringFromClass([(id)dev class]).UTF8String,
               (unsigned long long)dev.registryID, (__bridge void *)dev);
    });
    show(@"MTLCopyAllDevicesWithObserver", l);
    check(l.count > 0, @"MTLCopyAllDevicesWithObserver: at least one device");
    if (obs) MTLRemoveDeviceObserver(obs);
}

static void runtime_only(const char *path)
{
    printf("runtime: dlopen %s\n", path);
    void *h = dlopen(path, RTLD_NOW | RTLD_LOCAL);
    if (!h) { const char *e = dlerror(); printf("runtime: dlopen failed: %s\n", e ? e : "?"); check(0, @"runtime: the runtime loads"); return; }
    nvg_result (*open_fn)(const nvg_runtime_open_info *, nvg_runtime **) = dlsym(h, "nvg_runtime_open");
    const char *(*err_fn)(const nvg_runtime *) = dlsym(h, "nvg_runtime_error");
    nvg_result (*vk_fn)(nvg_runtime *, nvg_vk_entry *) = dlsym(h, "nvg_runtime_vk");
    void (*close_fn)(nvg_runtime *) = dlsym(h, "nvg_runtime_close");
    check(open_fn && err_fn && vk_fn && close_fn, @"runtime: exports nvg_runtime_open/error/vk/close");
    if (!open_fn || !err_fn || !vk_fn || !close_fn) return;
    nvg_runtime *rt = NULL;
    nvg_runtime_open_info oi = { { NVG_STRUCT_RUNTIME_OPEN_INFO, sizeof oi }, NVG_API_VERSION, NVG_BINDING_ABI_VERSION, 0, 0, "nvgmetal-devices" };
    nvg_result r = open_fn(&oi, &rt);
    if (r) {
        const char *e = err_fn(NULL);
        printf("runtime: nvg_runtime_open failed (%d): %s\n", (int)r, e ? e : "(no error text)");
        check(0, @"runtime: nvg_runtime_open");
        return;
    }
    check(1, @"runtime: nvg_runtime_open");
    nvg_vk_entry ve = { { NVG_STRUCT_VK_ENTRY, sizeof ve }, 0, 0, NULL };
    r = vk_fn(rt, &ve);
    if (r) { const char *e = err_fn(rt); printf("runtime: nvg_runtime_vk failed (%d): %s\n", (int)r, e ? e : "(no error text)"); }
    else printf("runtime: ICD interface version %u, vkGetInstanceProcAddr %p\n", ve.icd_interface_version, (void *)ve.get_instance_proc_addr);
    check(r == 0, @"runtime: nvg_runtime_vk (the ICD's interface negotiation)");
    close_fn(rt);
}

int main(int argc, char **argv)
{
    @autoreleasepool {
        setvbuf(stdout, NULL, _IONBF, 0);
        BOOL copy_first = NO, rt_only = NO;
        const char *rt = "/Library/GPUBundles/NVGMetal.bundle/Contents/MacOS/libnvg_vulkan.dylib";
        for (int i = 1; i < argc; i++) {
            if (!strcmp(argv[i], "--copy-first")) copy_first = YES;
            else if (!strcmp(argv[i], "--runtime-only")) rt_only = YES;
            else if (!strcmp(argv[i], "--runtime") && i + 1 < argc) rt = argv[++i];
            else { fprintf(stderr, "usage: %s [--copy-first | --runtime-only] [--runtime PATH]\n", argv[0]); return 2; }
        }
        /* NVGMetal logs through syslog(LOG_NOTICE, "NVGMetal: ..."): LOG_PERROR copies this process's lines to stderr */
        openlog("nvgmetal_devices", LOG_PID | LOG_PERROR, LOG_USER);
        printf("nvgmetal_devices: pid %d, mode %s\n", getpid(), rt_only ? "runtime-only" : copy_first ? "copy-first" : "default");
        codesign_flags();
        accelerators();
        seen_dev = [NSMutableArray array]; seen_where = [NSMutableArray array];
        if (rt_only) runtime_only(rt);
        else if (copy_first) { step_copy(@"MTLCopyAllDevices 1"); step_copy(@"MTLCopyAllDevices 2"); step_observer(); step_default(); }
        else { step_default(); step_copy(@"MTLCopyAllDevices 1"); step_copy(@"MTLCopyAllDevices 2"); step_observer(); }
        printf("NVGMETAL_DEVICES %s (%d failed)\n", fails ? "FAIL" : "PASS", fails);
        return fails ? 1 : 0;
    }
}
