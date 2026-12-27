/* SPDX-License-Identifier: GPL-3.0-only
 * nvg_machowrap ELF OUT: the signed-twin container of B2 (docs/B2-AMFI.md) without clang, for a Mac with no Xcode: an
 * x86_64 dylib whose __TEXT,__nvg_elf section is ELF byte for byte, at a 16 KiB offset, ready for codesign. It has no
 * code and no symbols; native/inproc/nvg_loader.c (wrapper_open) only reads the section and registers the signature. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define PAGE 0x4000ull

static unsigned char h[PAGE];
static size_t at = 32;
static uint32_t ncmds;
static void w32(size_t o, uint32_t v) { for (int i = 0; i < 4; i++) h[o + i] = (unsigned char)(v >> 8 * i); }
static void w64(size_t o, uint64_t v) { w32(o, (uint32_t)v); w32(o + 4, (uint32_t)(v >> 32)); }
static size_t cmd(uint32_t id, uint32_t size) { size_t o = at; w32(o, id); w32(o + 4, size); at += size; ncmds++; return o; }
static size_t segment(const char *name, uint64_t va, uint64_t vsize, uint64_t off, uint64_t fsize, uint32_t prot, uint32_t nsects) {
    size_t o = cmd(0x19, 72 + 80 * nsects);                       /* LC_SEGMENT_64 */
    memcpy(h + o + 8, name, strlen(name));
    w64(o + 24, va); w64(o + 32, vsize); w64(o + 40, off); w64(o + 48, fsize);
    w32(o + 56, prot); w32(o + 60, prot); w32(o + 64, nsects);
    return o + 72;
}

int main(int argc, char **argv)
{
    if (argc != 3) { fprintf(stderr, "usage: %s ELF OUT\n", argv[0]); return 2; }
    FILE *in = fopen(argv[1], "rb");
    if (!in || fseek(in, 0, SEEK_END)) { perror(argv[1]); return 1; }
    long n = ftell(in);
    if (n < 4 || n > (600l << 20) || fseek(in, 0, SEEK_SET)) { fprintf(stderr, "%s: size\n", argv[1]); return 1; }
    uint64_t text = PAGE + (((uint64_t)n + PAGE - 1) & ~(PAGE - 1));
    unsigned char *body = calloc(1, text - PAGE);
    if (!body || fread(body, 1, (size_t)n, in) != (size_t)n || memcmp(body, "\177ELF", 4)) { fprintf(stderr, "%s: not an ELF\n", argv[1]); return 1; }
    fclose(in);

    size_t s = segment("__TEXT", 0, text, 0, text, 5, 1);
    memcpy(h + s, "__nvg_elf", 9); memcpy(h + s + 16, "__TEXT", 6);
    w64(s + 32, PAGE); w64(s + 40, (uint64_t)n); w32(s + 48, PAGE); w32(s + 52, 14);
    segment("__LINKEDIT", text, PAGE, text, 8, 1, 0);

    const char *slash = strrchr(argv[2], '/');
    char id[512];
    if (snprintf(id, sizeof id, "@rpath/%s", slash ? slash + 1 : argv[2]) >= (int)sizeof id) return 1;
    uint32_t len = (uint32_t)((24 + strlen(id) + 8) & ~7ull);
    size_t o = cmd(0x0d, len);                                    /* LC_ID_DYLIB */
    w32(o + 8, 24); w32(o + 16, 0x10000); w32(o + 20, 0x10000); memcpy(h + o + 24, id, strlen(id));
    o = cmd(0x32, 24);                                            /* LC_BUILD_VERSION: macOS 15.0 */
    w32(o + 8, 1); w32(o + 12, 0xf0000); w32(o + 16, 0xf0000);
    o = cmd(0x02, 24);                                            /* LC_SYMTAB: empty */
    w32(o + 8, (uint32_t)text); w32(o + 16, (uint32_t)text); w32(o + 20, 8);
    cmd(0x0b, 80);                                                /* LC_DYSYMTAB: empty */
    w32(0, 0xfeedfacf); w32(4, 0x01000007); w32(8, 3); w32(12, 6); /* x86_64, MH_DYLIB */
    w32(16, ncmds); w32(20, (uint32_t)(at - 32)); w32(24, 0x85);   /* NOUNDEFS | DYLDLINK | TWOLEVEL */

    static const unsigned char strtab[8] = { ' ', 0 };
    FILE *out = fopen(argv[2], "wb");
    if (!out || fwrite(h, 1, PAGE, out) != PAGE || fwrite(body, 1, text - PAGE, out) != text - PAGE ||
        fwrite(strtab, 1, 8, out) != 8 || fclose(out)) { perror(argv[2]); return 1; }
    free(body);
    return 0;
}
