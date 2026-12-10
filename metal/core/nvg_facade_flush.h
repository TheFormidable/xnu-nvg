/* nvg_facade_flush.h - sends the facade's recent calls to the log when NVGMetal gets a refusal the facade did not
 * report. libnvg_abi.dylib is loaded as a dependency of a RTLD_LOCAL runtime, so dlsym(RTLD_DEFAULT) does not find its
 * symbols (the K1 24H241 boot of 16:25 got no flush): the loaded image is looked up by name. */
#ifndef NVG_FACADE_FLUSH_H
#define NVG_FACADE_FLUSH_H
#ifdef __APPLE__
#include <dlfcn.h>
#include <mach-o/dyld.h>
#include <string.h>
static inline void nvg_facade_flush(const char *why)
{
    for (uint32_t i = 0, n = _dyld_image_count(); i < n; i++) {
        const char *name = _dyld_get_image_name(i);
        const char *base = name ? strrchr(name, '/') : 0;
        if (!base || strcmp(base + 1, "libnvg_abi.dylib")) continue;
        void *lib = dlopen(name, RTLD_LAZY | RTLD_NOLOAD);
        if (!lib) return;
        void (*flush)(const char *) = (void (*)(const char *))dlsym(lib, "nvg_vfd_note_flush");
        if (flush) flush(why);
        dlclose(lib);
        return;
    }
}
#else
static inline void nvg_facade_flush(const char *why) { (void)why; }
#endif
#endif
