// SPDX-License-Identifier: Apache-2.0
/* NVGVideo's VideoToolbox decoder, registered by NVGMetal in the processes that use both. VideoToolbox takes decoders from
 * /Library/Video/Plug-Ins only when Apple signed them (metal/video/VT-INTEGRACION.md), so the library that makes a process
 * use this GPU offers it there: Contents/MacOS/NVGVideoDecoder (metal/video/vtplugin), opened when VideoToolbox is in the
 * process (now or loaded later), on a background queue: the device may be created from inside VideoToolbox's own list.
 * A session made before that gets the software decoder, as without this file.
 * Not in WindowServer or loginwindow, nor (until it is proven) in VTDecoderXPCService, which decodes for every app.
 * Off: NVGMETAL_VIDEO=0 in the environment, or boot-arg nvgavideo=0 (NVGA then publishes no NVGVideoDecode). */
#import "NVGMTLInternal.h"
#import <IOKit/IOKitLib.h>
#include <dlfcn.h>
#include <mach-o/dyld.h>
#include <stdatomic.h>

static void register_decoder(void)
{
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        Dl_info me;
        if (!dladdr((const void *)register_decoder, &me) || !me.dli_fname) return;
        NSString *p = [[@(me.dli_fname) stringByDeletingLastPathComponent] stringByAppendingPathComponent:@"NVGVideoDecoder"];
        void *h = dlopen(p.fileSystemRepresentation, RTLD_NOW | RTLD_LOCAL);
        int32_t (*reg)(void) = h ? (int32_t (*)(void))dlsym(h, "NVGVideoDecoder_Register") : NULL;
        if (!reg) { NVGMTLLog("video: no decoder in %s: %s", getprogname(), dlerror()); return; }
        int32_t e = reg();
        NVGMTLLog("video: H.264/HEVC decoder registered in %s: %d", getprogname(), e);
    });
}

/* dyld calls this under its lock, for the images already in the process and for each new one: only queue the work */
static void image_added(const struct mach_header *mh, intptr_t slide)
{
    (void)slide;
    static atomic_flag seen = ATOMIC_FLAG_INIT;
    Dl_info i;
    if (!dladdr(mh, &i) || !i.dli_fname || !strstr(i.dli_fname, "/VideoToolbox.framework/")) return;
    if (!atomic_flag_test_and_set(&seen)) dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{ register_decoder(); });
}

void NVGMTLVideoStart(mach_port_t accelerator)
{
    static const char *const never[] = { "WindowServer", "loginwindow", "VTDecoderXPCService", "VTEncoderXPCService" };
    static dispatch_once_t once;
    const char *e = getenv("NVGMETAL_VIDEO");
    if (e && e[0] == '0') return;
    for (unsigned i = 0; i < sizeof never / sizeof *never; i++) if (!strcmp(getprogname(), never[i])) return;
    CFTypeRef on = IORegistryEntryCreateCFProperty(accelerator, CFSTR("NVGVideoDecode"), NULL, 0);
    BOOL yes = on && CFGetTypeID(on) == CFBooleanGetTypeID() && CFBooleanGetValue(on);
    if (on) CFRelease(on);
    if (yes) dispatch_once(&once, ^{ _dyld_register_func_for_add_image(image_added); });
}
