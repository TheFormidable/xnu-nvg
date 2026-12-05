/* SPDX-License-Identifier: Apache-2.0
 *
 * nvga_ctl publish [nvgmetal|fork|applegl|zink]
 *     A6 (docs/NVGA-A6-publicacion.md §6): what NVGAccelerator publishes for WindowServer, read from ioreg, without
 *     root. With an argument (root), choose from NVGA's closed lists the Metal plugin (nvgmetal, fork) or the OpenGL
 *     bundle (applegl: Apple's over Metal, the default; zink: the fork's NVKZinkGLDriver) that `metal on` publishes.
 *
 * Read and checked, each line PASS / FAIL / INFO:
 *   1. The PCI device of the RTX 5050 (the provider): "nvga-layout" must start with "ok:" (the guard ran and let NVGA
 *      attach), and "nvga-layout-vtables" is shown (reported only).
 *   2. NVGAccelerator: "nvga-state" = started, "nvga-layout" = the provider's, "nvga-stay-loaded" = held,
 *      IOAccelRevision 2, "nvga-metal-plugin" and "nvga-gl" each one of its list.
 *   3. Metal and OpenGL together: with "nvga-metal" true, MetalPluginName, MetalPluginClassName and IOGLBundleName are
 *      all present and name the chosen plugin and bundle; with it false, none of the three.
 *   4. "nvga-wsurf" (what WindowServer asked of the legacy surface and 2D context): shown whole, INFO only.
 * Exit status 0 only when no line says FAIL. A K1 boot runs it once before login and once after `metal on`.
 */
#include <stdio.h>
#include <string.h>
#include <CoreFoundation/CoreFoundation.h>
#include <IOKit/IOKitLib.h>

static int pub_failed;

static void line(int ok, const char *what, const char *detail)
{
    printf("%s  %s%s%s\n", ok > 0 ? "PASS" : ok < 0 ? "INFO" : "FAIL", what, detail ? ": " : "", detail ? detail : "");
    if (ok == 0)
        pub_failed++;
}

/* a string property, or "" if absent / not a string */
static const char *str_prop(io_registry_entry_t e, const char *key, char *buf, size_t len)
{
    buf[0] = 0;
    CFStringRef k = CFStringCreateWithCString(kCFAllocatorDefault, key, kCFStringEncodingUTF8);
    CFTypeRef v = IORegistryEntryCreateCFProperty(e, k, kCFAllocatorDefault, 0);
    CFRelease(k);
    if (v && CFGetTypeID(v) == CFStringGetTypeID())
        CFStringGetCString((CFStringRef) v, buf, (CFIndex) len, kCFStringEncodingUTF8);
    if (v)
        CFRelease(v);
    return buf;
}

static int has_prop(io_registry_entry_t e, const char *key)
{
    CFStringRef k = CFStringCreateWithCString(kCFAllocatorDefault, key, kCFStringEncodingUTF8);
    CFTypeRef v = IORegistryEntryCreateCFProperty(e, k, kCFAllocatorDefault, 0);
    CFRelease(k);
    if (v)
        CFRelease(v);
    return v != NULL;
}

static long long num_prop(io_registry_entry_t e, const char *key)
{
    long long n = -1;
    CFStringRef k = CFStringCreateWithCString(kCFAllocatorDefault, key, kCFStringEncodingUTF8);
    CFTypeRef v = IORegistryEntryCreateCFProperty(e, k, kCFAllocatorDefault, 0);
    CFRelease(k);
    if (v && CFGetTypeID(v) == CFNumberGetTypeID())
        CFNumberGetValue((CFNumberRef) v, kCFNumberLongLongType, &n);
    if (v && CFGetTypeID(v) == CFBooleanGetTypeID())
        n = CFBooleanGetValue((CFBooleanRef) v) ? 1 : 0;
    if (v)
        CFRelease(v);
    return n;
}

static void show_dict(io_registry_entry_t e, const char *key)
{
    CFStringRef k = CFStringCreateWithCString(kCFAllocatorDefault, key, kCFStringEncodingUTF8);
    CFTypeRef v = IORegistryEntryCreateCFProperty(e, k, kCFAllocatorDefault, 0);
    CFRelease(k);
    if (!v || CFGetTypeID(v) != CFDictionaryGetTypeID()) {
        line(-1, key, "ausente");
        if (v)
            CFRelease(v);
        return;
    }
    CFIndex n = CFDictionaryGetCount((CFDictionaryRef) v);
    const void *ks[64], *vs[64];
    if (n > 64)
        n = 64;
    CFDictionaryGetKeysAndValues((CFDictionaryRef) v, ks, vs);
    printf("INFO  %s:", key);
    for (CFIndex i = 0; i < n; i++) {
        char kb[64];
        long long x = 0;
        if (CFGetTypeID(ks[i]) != CFStringGetTypeID() || CFGetTypeID(vs[i]) != CFNumberGetTypeID())
            continue;
        CFStringGetCString((CFStringRef) ks[i], kb, sizeof kb, kCFStringEncodingUTF8);
        CFNumberGetValue((CFNumberRef) vs[i], kCFNumberLongLongType, &x);
        printf(" %s=0x%llx", kb, x);
    }
    printf("\n");
    CFRelease(v);
}

static int choose(io_service_t s, const char *which)
{
    const int gl = !strcmp(which, "applegl") || !strcmp(which, "zink");
    if (!gl && strcmp(which, "nvgmetal") && strcmp(which, "fork")) {
        fprintf(stderr, "usage: nvga_ctl publish [nvgmetal|fork|applegl|zink]\n");
        return 0;
    }
    const char *key = gl ? "nvga-gl" : "nvga-metal-plugin";
    const char *want = !strcmp(which, "applegl") ? "apple" : which;
    CFStringRef k = CFStringCreateWithCString(kCFAllocatorDefault, key, kCFStringEncodingUTF8);
    CFStringRef v = CFStringCreateWithCString(kCFAllocatorDefault, want, kCFStringEncodingUTF8);
    kern_return_t kr = IORegistryEntrySetCFProperty(s, k, v);
    CFRelease(v);
    CFRelease(k);
    char got[64], d[128];
    str_prop(s, key, got, sizeof got);
    snprintf(d, sizeof d, "0x%x, %s = %s%s", kr, key, got, kr == kIOReturnNotPrivileged ? " (hace falta root)" : "");
    line(kr == KERN_SUCCESS && !strcmp(got, want), gl ? "elegir OpenGL" : "elegir plugin", d);
    return kr == KERN_SUCCESS && !strcmp(got, want);
}

int nvga_ctl_publish(int argc, char **argv)
{
    io_service_t s = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching("NVGAccelerator"));
    io_registry_entry_t pci = IO_OBJECT_NULL;
    char a[768], b[768], d[1024];
    if (!s) {
        /* a refused probe leaves no NVGAccelerator: the verdict is on the PCI function of the NVIDIA GPU */
        io_iterator_t it = IO_OBJECT_NULL;
        if (IOServiceGetMatchingServices(kIOMainPortDefault, IOServiceMatching("IOPCIDevice"), &it) == KERN_SUCCESS) {
            io_registry_entry_t e;
            while ((e = IOIteratorNext(it))) {
                if (has_prop(e, "nvga-layout") && !pci)
                    pci = e;
                else
                    IOObjectRelease(e);
            }
            IOObjectRelease(it);
        }
        line(0, "NVGAccelerator", "no está (¿auxKC?, ¿nvga=1 nvgaccel=1?)");
        if (pci) {
            line(-1, "nvga-layout (PCI)", str_prop(pci, "nvga-layout", a, sizeof a));
            line(-1, "nvga-layout-vtables (PCI)", str_prop(pci, "nvga-layout-vtables", b, sizeof b));
            IOObjectRelease(pci);
        } else {
            line(-1, "nvga-layout", "ningún dispositivo PCI lo tiene: la guardia no llegó a correr");
        }
        return 1;
    }
    if (argc > 0 && !choose(s, argv[0])) {
        IOObjectRelease(s);
        return 1;
    }
    IORegistryEntryGetParentEntry(s, kIOServicePlane, &pci);

    /* 1 */
    str_prop(pci, "nvga-layout", a, sizeof a);
    line(!strncmp(a, "ok:", 3), "nvga-layout (PCI)", a[0] ? a : "ausente");
    line(-1, "nvga-layout-vtables (PCI)", str_prop(pci, "nvga-layout-vtables", b, sizeof b)[0] ? b : "ausente");

    /* 2 */
    line(!strcmp(str_prop(s, "nvga-state", b, sizeof b), "started"), "nvga-state", b);
    line(!strcmp(str_prop(s, "nvga-layout", b, sizeof b), a), "nvga-layout (acelerador) = la del PCI", b);
    line(!strcmp(str_prop(s, "nvga-stay-loaded", b, sizeof b), "held"), "nvga-stay-loaded", b[0] ? b : "ausente");
    snprintf(d, sizeof d, "%lld", num_prop(s, "IOAccelRevision"));
    line(num_prop(s, "IOAccelRevision") == 2, "IOAccelRevision", d);
    str_prop(s, "nvga-metal-plugin", b, sizeof b);
    int nvgmetal = !strcmp(b, "nvgmetal"), fork = !strcmp(b, "fork");
    line(nvgmetal || fork, "nvga-metal-plugin", b[0] ? b : "ausente");
    str_prop(s, "nvga-gl", b, sizeof b);
    int zink = !strcmp(b, "zink");
    line(zink || !strcmp(b, "apple"), "nvga-gl", b[0] ? b : "ausente");

    /* 3 */
    long long armed = num_prop(s, "nvga-metal");
    char name[256], cls[128], gl[128];
    str_prop(s, "MetalPluginName", name, sizeof name);
    str_prop(s, "MetalPluginClassName", cls, sizeof cls);
    str_prop(s, "IOGLBundleName", gl, sizeof gl);
    snprintf(d, sizeof d, "nvga-metal %s; MetalPluginName \"%s\", MetalPluginClassName \"%s\", IOGLBundleName \"%s\"",
             armed == 1 ? "sí" : armed == 0 ? "no" : "ausente", name, cls, gl);
    if (armed == 1) {
        const char *want_name = nvgmetal ? "../../../Library/GPUBundles/NVGMetal" : "../../../Library/GPUBundles/NVMTLDriver";
        const char *want_cls = nvgmetal ? "NVGMTLDevice" : "NVMTLDevice";
        const char *want_gl = zink ? "NVKZinkGLDriver" : "AppleMetalOpenGLRenderer";
        line(!strcmp(name, want_name) && !strcmp(cls, want_cls) && !strcmp(gl, want_gl),
             "Metal + OpenGL publicados juntos", d);
    } else {
        line(!name[0] && !cls[0] && !gl[0], "sin Metal ni OpenGL publicados", d);
    }

    /* 4 */
    show_dict(s, "nvga-wsurf");

    IOObjectRelease(pci);
    IOObjectRelease(s);
    printf("%s: publish, %d fallos\n", pub_failed ? "FAIL" : "PASS", pub_failed);
    return pub_failed ? 1 : 0;
}
