/* test_link ENTRY.bc LINKED.bc ENTRY NAME : air2nvvm_link as NVGMTLLinkFunction calls it (NAME: the linked function's
 * specializedName), then the translation. Exit 0 when the module translates. */
#include <stdio.h>
#include <stdlib.h>
#include "air2nvvm_api.h"
static void *slurp(const char *p, size_t *n) {
    FILE *f = fopen(p, "rb");
    if (!f) { perror(p); exit(2); }
    fseek(f, 0, SEEK_END); *n = (size_t)ftell(f); rewind(f);
    void *b = malloc(*n);
    if (!b || fread(b, 1, *n, f) != *n) { perror(p); exit(2); }
    fclose(f);
    return b;
}
int main(int argc, char **argv) {
    if (argc != 5) return 2;
    size_t n, ln;
    void *e = slurp(argv[1], &n), *l = slurp(argv[2], &ln);
    const void *mods[1] = { l };
    const size_t lens[1] = { ln };
    const char *names[1] = { argv[4] };
    uint8_t *bc = NULL; size_t len = 0; char *err = NULL;
    if (air2nvvm_link(e, n, argv[3], mods, lens, names, 1, &bc, &len, &err) != AIR2NVVM_OK) {
        fprintf(stderr, "link: %s\n", err ? err : "?"); return 1;
    }
    const char *opts[] = { "--entry", argv[3], "--link-auto", "--heap-index", "raw" };
    struct air2nvvm_out o = {0};
    if (air2nvvm_translate(bc, len, 5, opts, &o) != AIR2NVVM_OK) { fprintf(stderr, "translate refused: %s\n", o.error ? o.error : "?"); return 1; }
    return 0;
}
