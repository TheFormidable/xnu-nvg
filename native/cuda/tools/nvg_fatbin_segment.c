/* SPDX-License-Identifier: GPL-3.0-only */
/* nvg-fatbin-segment OBJECT...: moves the device image of a CUDA object to a Mach-O segment of its own.
 *
 * clang writes the image (__nv_fatbin) and the pointer the program registers it by (__fatbin) in one segment, __NV_CUDA.
 * Apple's ld keeps the pointers of a segment as chained fixups, whose starts are counted in 16 bits of 4 KB pages: past
 * 256 MB there is no place for them, and ld crashes. A library with many kernels has such an image. In a segment of its own
 * (__NV_FATBIN) it holds no pointers and there is nothing to chain. bin/nvg-cuda-clang++ runs this on what it compiles, so
 * that the link needs no option, whichever compiler does it. Only the name of the segment changes, in place.
 * A file that is not a Mach-O object (LLVM bitcode, for one) is left as it is. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
enum { HEADER = 32, SEGMENT = 72, SECTION = 80, LC_SEGMENT_64_ = 0x19, MH_OBJECT_ = 1 };
static uint32_t u32(const unsigned char *p) { uint32_t v; memcpy(&v, p, sizeof v); return v; }
static int fail(const char *file, const char *why) { fprintf(stderr, "nvg-fatbin-segment: %s: %s\n", file, why); return 1; }
static int move(const char *file)
{
    static const char from[16] = "__NV_CUDA", to[16] = "__NV_FATBIN", image[16] = "__nv_fatbin";
    unsigned char h[HEADER]; FILE *f = fopen(file, "r+b");
    if (!f) return fail(file, "cannot open it to write");
    if (fread(h, 1, sizeof h, f) != sizeof h || u32(h) != 0xfeedfacfu || u32(h + 12) != MH_OBJECT_) return fclose(f), 0;
    const uint32_t ncmds = u32(h + 16), size = u32(h + 20); unsigned char *c = malloc(size ? size : 1); int bad = !c || fread(c, 1, size, f) != size;
    uint32_t p = 0;
    for (uint32_t i = 0; !bad && i < ncmds; i++) {
        if (size - p < 8 || u32(c + p + 4) < 8 || u32(c + p + 4) > size - p) { bad = 1; break; }
        const uint32_t len = u32(c + p + 4);
        if (u32(c + p) == LC_SEGMENT_64_ && len >= SEGMENT) {
            const uint32_t n = u32(c + p + 64); if (n > (len - SEGMENT) / SECTION) { bad = 1; break; }
            for (uint32_t s = 0; !bad && s < n; s++) {
                const uint32_t q = p + SEGMENT + s * SECTION;
                if (!memcmp(c + q, image, 16) && !memcmp(c + q + 16, from, 16)) bad = fseek(f, (long)(HEADER + q + 16), SEEK_SET) || fwrite(to, 1, 16, f) != 16;
            }
        }
        p += len;
    }
    free(c); if (fclose(f)) bad = 1;
    return bad ? fail(file, "not a whole Mach-O object, or it could not be written") : 0;
}
int main(int argc, char **argv)
{
    int bad = 0; for (int i = 1; i < argc; i++) bad |= move(argv[i]);
    return bad;
}
