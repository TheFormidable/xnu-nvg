// SPDX-License-Identifier: GPL-3.0-only
/* NVGVideo's VideoToolbox decoder, registered by NVGMetal in the processes that use both. VideoToolbox takes decoders from
 * /Library/Video/Plug-Ins only when Apple signed them (metal/video/VT-INTEGRACION.md), so the library that makes a process
 * use this GPU offers it there: Contents/MacOS/NVGVideoDecoder (metal/video/vtplugin), opened when VideoToolbox is in the
 * process (now or loaded later), on a background queue: the device may be created from inside VideoToolbox's own list.
 * A session made before that gets the software decoder, as without this file.
 * Not in WindowServer or loginwindow.
 * VTDecoderXPCService (it decodes for the sandboxed clients that hand their sessions to it: Safari's GPU process, Chromium with
 * its GPU sandbox, QuickTime when it delegates) maps this bundle, as Metal maps the GPU's bundle in every process, but creates
 * no Metal device, so NVGMTLVideoStart never runs there: it registers when the bundle is loaded (as the reference driver does
 * in that one process). Its sandbox opens NVGAccelerator and the RM test client and the runtime loads (VT-INTEGRACION.md, K1
 * 12-dic). Off there alone: boot-arg nvgvtxpc=0.
 * VTEncoderXPCService (encodes for replayd's screen recording and others) maps this bundle only when VideoToolbox looks up an
 * encoder that has an IORegistry dependency (measured 29-Dec: an HEVC session does, through VTCopyRenderIDArrayForIORegistryKey
 * and MTLCopyAllDevices; an H.264 session does not). Then the encoders alone are registered there, for the sessions that
 * follow. H.264 recording stays on Apple's software encoder: this does not reach it. Same boot-arg nvgvtxpc=0.
 * Off: NVGMETAL_VIDEO=0 in the environment, or boot-arg nvgavideo=0 (NVGA then publishes no NVGVideoDecode). */
#import "NVGMTLInternal.h"
#import <IOKit/IOKitLib.h>
#include <dlfcn.h>
#include <mach-o/dyld.h>
#include <stdatomic.h>
#include <sys/sysctl.h>

static void register_decoder(void)
{
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        Dl_info me;
        if (!dladdr((const void *)register_decoder, &me) || !me.dli_fname) return;
        NSString *p = [[@(me.dli_fname) stringByDeletingLastPathComponent] stringByAppendingPathComponent:@"NVGVideoDecoder"];
        void *h = dlopen(p.fileSystemRepresentation, RTLD_NOW | RTLD_LOCAL);
        if (!h) { NVGMTLLog("video: no decoder in %s: %s", getprogname(), dlerror()); return; }
        int32_t (*reg)(void) = strncmp(getprogname(), "VTEncoderXPCService", 19) ? (int32_t (*)(void))dlsym(h, "NVGVideoDecoder_Register") : NULL;
        if (reg) NVGMTLLog("video: H.264/HEVC decoder registered in %s: %d", getprogname(), reg());
        /* V1: the encoders (H.264/HEVC/AV1) live in the same library; not in the decode service, which never encodes */
        int32_t (*enc)(void) = strncmp(getprogname(), "VTDecoderXPCService", 19) ? (int32_t (*)(void))dlsym(h, "NVGVideoEncoder_Register") : NULL;
        if (enc) NVGMTLLog("video: encoders registered in %s: %d", getprogname(), enc());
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

static BOOL video_published(mach_port_t accelerator)
{
    CFTypeRef on = IORegistryEntryCreateCFProperty(accelerator, CFSTR("NVGVideoDecode"), NULL, 0);
    BOOL yes = on && CFGetTypeID(on) == CFBooleanGetTypeID() && CFBooleanGetValue(on);
    if (on) CFRelease(on);
    return yes;
}

static void watch_videotoolbox(void)
{
    static dispatch_once_t once;
    dispatch_once(&once, ^{ _dyld_register_func_for_add_image(image_added); });
}

void NVGMTLVideoStart(mach_port_t accelerator)
{
    static const char *const never[] = { "WindowServer", "loginwindow", "VTDecoderXPCService", "VTEncoderXPCService" };
    const char *e = getenv("NVGMETAL_VIDEO");
    if (e && e[0] == '0') return;
    for (unsigned i = 0; i < sizeof never / sizeof *never; i++) if (!strcmp(getprogname(), never[i])) return;   /* the service: below */
    if (video_published(accelerator)) watch_videotoolbox();
}

static BOOL boot_arg_off(const char *name)
{
    char args[1024] = { 0 }; size_t n = sizeof args - 1;
    if (sysctlbyname("kern.bootargs", args, &n, NULL, 0)) return NO;
    const size_t l = strlen(name);
    for (char *t = strtok(args, " "); t; t = strtok(NULL, " ")) if (!strncmp(t, name, l) && t[l] == '=' && t[l + 1] == '0') return YES;
    return NO;
}

/* VTDecoderXPCService and VTEncoderXPCService: registered at load, off the loader's thread (the registration dlopens the decoder) and not on a utility
 * queue (a session opened while the machine is busy would find no hardware decoder and keep the software one). */
__attribute__((constructor)) static void video_in_codec_service(void)
{
    if (strncmp(getprogname(), "VTDecoderXPCService", 19) && strncmp(getprogname(), "VTEncoderXPCService", 19)) return;
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        if (boot_arg_off("nvgvtxpc")) { NVGMTLLog("video: nvgvtxpc=0, no codecs in %s", getprogname()); return; }
        io_service_t acc = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching("NVGAccelerator"));
        BOOL yes = acc && video_published(acc);
        if (acc) IOObjectRelease(acc);
        if (!yes) { NVGMTLLog("video: NVGAccelerator does not publish NVGVideoDecode, no codecs in %s", getprogname()); return; }
        NVGMTLLog("video: codec service %s %d, registering at load", getprogname(), getpid());
        watch_videotoolbox();
    });
}
