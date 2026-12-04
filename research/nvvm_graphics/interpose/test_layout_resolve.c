/* CPU test of layout_resolve.h: the resolved words of an air2nvvm GLVC from a layout dump (NVG_AIR2NVVM_LOWERDUMP's
 * N-*.lower.txt) and C rules, written to out.glvc; tools/resolve_layout.py does the same in Python, and the two
 * outputs must be identical.
 * usage: test_layout_resolve <ours.glvc> <lower.txt> <model> <rules> <out.glvc> */
#include "layout_resolve.h"

static unsigned char *slurp(const char *p, size_t *n) {
    FILE *f = fopen(p, "rb"); if (!f) return NULL;
    fseek(f, 0, SEEK_END); long k = ftell(f); fseek(f, 0, SEEK_SET);
    unsigned char *b = malloc(k > 0 ? (size_t)k + 1 : 1);
    if (!b || fread(b, 1, (size_t)k, f) != (size_t)k) { fclose(f); free(b); return NULL; }
    fclose(f); b[k] = 0; *n = (size_t)k; return b;
}

int main(int argc, char **argv) {
    if (argc != 6) { fprintf(stderr, "usage: %s <ours.glvc> <lower.txt> <model> <rules> <out.glvc>\n", argv[0]); return 2; }
    size_t n, tn;
    unsigned char *g = slurp(argv[1], &n);
    char *t = (char *)slurp(argv[2], &tn);
    struct lr_rules rs = {0};
    if (!g || !t || n < 25 || *(uint32_t *)g != 4 || lr_load(argv[4], &rs)) { fprintf(stderr, "bad input\n"); return 1; }
    /* the layout from "layout set S binding B: 36 hex words" lines */
    static uint32_t mem[32][4096][36];
    struct lr_layout l = {0};
    for (char *p = t; (p = strstr(p, "layout set ")); p++) {
        unsigned s, b; int at = 0;
        if (sscanf(p, "layout set %u binding %u:%n", &s, &b, &at) != 2 || !at || s >= 32 || b >= 4096) continue;
        char *q = p + at;
        for (unsigned i = 0; i < 36; i++) mem[s][b][i] = (uint32_t)strtoul(q, &q, 16);
        if (s + 1 > l.nsets) l.nsets = s + 1;
        if (b + 1 > l.count[s]) l.count[s] = b + 1;
        l.entries[s] = &mem[s][0][0];
    }
    unsigned char *z = memchr(g + 24, 0, n - 24);
    if (!z) return 1;
    char note[256] = "";
    int k = lr_resolve((uint32_t *)(z + 1), *(uint32_t *)(g + 4), (uint32_t)atoi(argv[3]), &l, &rs, note, sizeof note);
    if (k < 0) { fprintf(stderr, "%s\n", note); return 1; }
    FILE *f = fopen(argv[5], "wb");
    if (!f || fwrite(g, 1, n, f) != n) return 1;
    fclose(f);
    printf("%d words set from the layout\n", k);
    return 0;
}
