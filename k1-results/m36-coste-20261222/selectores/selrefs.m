#import <Foundation/Foundation.h>
#include <dlfcn.h>
#include <mach-o/dyld.h>
#include <mach-o/getsect.h>
#include <objc/runtime.h>
int main(int argc, char **argv) {
  const char *want[] = { "supportsRaytracing", "supportsRaytracingFromRender", "accelerationStructureSizesWithDescriptor:", 0 };
  for (int i = 1; i < argc; i++) if (!dlopen(argv[i], RTLD_LAZY)) fprintf(stderr, "no dlopen %s: %s\n", argv[i], dlerror());
  for (uint32_t k = 0; k < _dyld_image_count(); k++) {
    const char *n = _dyld_get_image_name(k); int hit = 0;
    for (int i = 1; i < argc; i++) if (strstr(n, strrchr(argv[i], '/') + 1)) hit = 1;
    if (!hit) continue;
    const struct mach_header_64 *h = (const void *)_dyld_get_image_header(k); char out[512] = ""; unsigned long sz; int total = 0;
    const char *segs[] = { "__DATA", "__DATA_CONST", "__AUTH_CONST", 0 };
    for (int s = 0; segs[s]; s++) { SEL *r = (SEL *)getsectiondata(h, segs[s], "__objc_selrefs", &sz); if (!r) continue; total += sz / 8;
      for (unsigned long j = 0; j < sz / 8; j++) for (int w = 0; want[w]; w++) if (!strcmp(sel_getName(r[j]), want[w]) && !strstr(out, want[w])) { strcat(out, want[w]); strcat(out, " "); } }
    printf("%s (%d selrefs): %s\n", n, total, *out ? out : "(ninguno)");
  }
}
