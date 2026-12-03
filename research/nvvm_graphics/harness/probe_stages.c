/* Staged probe: create -> lower -> serialize -> compile (NVVM IR -> ucode), each stage
 * traced. Settings as in probe_lower: region:off=value. Stage list via env STAGES. */
#include "trace.h"
#include <dlfcn.h>

typedef void *(*lookup_fn)(const char *);
typedef int (*getif_fn)(uint64_t, const uint64_t *, void **);
static const char *where(uint64_t rip) {
    static char b[256]; Dl_info di;
    if (dladdr((void *)rip, &di) && di.dli_fname) {
        const char *n = strrchr(di.dli_fname, '/'); n = n ? n + 1 : di.dli_fname;
        snprintf(b, sizeof b, "%.20s+0x%lx", n + 13, (unsigned long)(rip - (uint64_t)di.dli_fbase));
    } else snprintf(b, sizeof b, "0x%lx", (unsigned long)rip);
    return b;
}
static int notrace;
static void dump(int all) {
    for (size_t i = 0; i < tr_nlog; i++) {
        int dup = 0;
        for (size_t j = 0; j < i && !dup; j++)
            dup = tr_log[j].region == tr_log[i].region && tr_log[j].off == tr_log[i].off && tr_log[j].write == tr_log[i].write;
        if (!dup && (all || !tr_log[i].write)) printf("    %-5s %c +0x%03x  %s\n", tr_regions[tr_log[i].region].name, tr_log[i].write ? 'W' : 'R', tr_log[i].off, where(tr_log[i].rip));
    }
    tr_nlog = 0;
}
static void *a_alloc(void *c, size_t n) { (void)c; return malloc(n); }
static void a_free(void *c, void *p) { (void)c; free(p); }
static void *alloc_tbl[16] = { (void *)a_alloc, (void *)a_free }; /* 0x80-byte callback table; slots 2..15 null */
/* CBSPY=1: fill slots 2..15 with loggers to discover the callback contract (CPU only). */
#define SPY(n) static uint64_t spy##n(uint64_t a, uint64_t b, uint64_t c, uint64_t d) { \
    fprintf(stderr, "[cb%d] %lx %lx %lx %lx\n", n, (unsigned long)a, (unsigned long)b, (unsigned long)c, (unsigned long)d); \
    if (getenv("CBSTR") && c && c < 1u << 24 && b > 0x10000) fprintf(stderr, "[cb%d str] %.*s\n", n, (int)c, (char *)b); return 0; }
SPY(2) SPY(3) SPY(4) SPY(6) SPY(7) SPY(8) SPY(9) SPY(10) SPY(11) SPY(12) SPY(13) SPY(14) SPY(15)
static void spy_install(void) {
    void *t[16] = { 0, 0, (void *)spy2, (void *)spy3, (void *)spy4, 0, (void *)spy6, (void *)spy7, (void *)spy8, (void *)spy9,
                    (void *)spy10, (void *)spy11, (void *)spy12, (void *)spy13, (void *)spy14, (void *)spy15 };
    for (int i = 2; i < 16; i++) alloc_tbl[i] = t[i];
}
#include <sys/uio.h>
#include <unistd.h>
static int readable(void *p) { char t[32]; struct iovec l = { t, 32 }, r = { p, 32 }; return process_vm_readv(getpid(), &l, 1, &r, 1, 0) == 32; }
static void hexptrs(const char *nm, uint8_t *b, unsigned n) {
    for (unsigned q = 0; q < n; q += 8) {
        uint64_t v = *(uint64_t *)(b + q); printf("   %s+0x%02x = 0x%016lx", nm, q, (unsigned long)v);
        if (v > 0x10000 && v < 0x7fffffffffff && readable((void *)v)) { uint8_t *w = (uint8_t *)v; printf("  ->"); for (int i = 0; i < 32; i++) printf(" %02x", w[i]); }
        printf("\n");
    }
}
static void *alloc_obj = alloc_tbl;

static uint8_t *region(const char *rn) {
    for (int i = 0; i < tr_nregions; i++) if (!strcmp(tr_regions[i].name, rn)) return tr_regions[i].base;
    return tr_alloc(strdup(rn), 0x2000);
}
static int apply(const char *arg) {
    char rn[32]; unsigned off; char val[512];
    if (sscanf(arg, "%31[^:]:%x=%511s", rn, &off, val) != 3) return -1;
    uint8_t *base = region(rn);
    switch (val[0]) {
    case '@': { FILE *f = fopen(val + 1, "rb"); if (!f) return -1; fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
                void *b = malloc(n); if (fread(b, 1, n, f) != (size_t)n) return -1; fclose(f); *(void **)(base + off) = b; *(uint64_t *)(base + off + 8) = n; break; }
    case '&': *(void **)(base + off) = region(val + 1); break;
    case 's': *(char **)(base + off) = strdup(val + 1); break;
    case 'd': *(uint32_t *)(base + off) = (uint32_t)strtoul(val + 1, 0, 0); break;
    case 'b': *(uint8_t *)(base + off) = (uint8_t)strtoul(val + 1, 0, 0); break;
    case 'A': *(void **)(base + off) = &alloc_obj; break;
    case 'L': { /* descriptor-layout table read by Lower at in+0x48: L<nsets>:<bindings per set>
                   layout: u32 ?, u32 nsets, u32 count[32] @+8, ptr binding_info[32] @+0x88 (0x90 bytes per binding, zeroed) */
                unsigned ns = 0, nb = 0; sscanf(val + 1, "%u:%u", &ns, &nb); uint8_t *t = calloc(1, 0x188);
                *(uint32_t *)(t + 4) = ns;
                for (unsigned i = 0; i < ns && i < 32; i++) { *(uint32_t *)(t + 8 + 4 * i) = nb; *(void **)(t + 0x88 + 8 * i) = calloc(nb ? nb : 1, 0x90); }
                *(void **)(base + off) = t; break; }
    case 'x': { size_t n = strlen(val + 1) / 2; uint8_t *b = calloc(1, n + 64); /* raw bytes, little-endian as written */
                for (size_t i = 0; i < n; i++) sscanf(val + 1 + 2 * i, "%2hhx", &b[i]); *(void **)(base + off) = b; break; }
    default: *(uint64_t *)(base + off) = strtoull(val, 0, 0);
    }
    return 0;
}
int main(int argc, char **argv) {
    setvbuf(stdout, NULL, _IONBF, 0);
    const char *dir = argv[1]; int mode = atoi(argv[2]);
    const char *stages = getenv("STAGES") ? getenv("STAGES") : "lower,serialize,compile";
    int verbose = getenv("V") != NULL;
    char p[1024];
    snprintf(p, sizeof p, "%s/libnvidia-gpucomp.so.620.70.06", dir); void *gc = dlopen(p, RTLD_NOW | RTLD_LOCAL);
    snprintf(p, sizeof p, "%s/libnvidia-glvkspirv.so.620.70.06", dir); void *gv = dlopen(p, RTLD_NOW | RTLD_LOCAL);
    if (!gc || !gv) { puts(dlerror()); return 1; }
    lookup_fn look = (lookup_fn)dlsym(gv, "__nvvm_p9Q27wN5qg");
    getif_fn getif = (getif_fn)dlsym(gc, "nvGetCompilerInterface");
    void *spv_if = NULL; const uint64_t k[2] = {1, 1}; getif(0x474c535049525643ull, k, &spv_if);
    notrace = getenv("NOTRACE") != NULL;
    if (getenv("CBSPY")) spy_install();
    if (!notrace) tr_install();
    uint8_t *req = region("req"), *in = region("in"), *out = region("out"), *creq = region("creq"), *res = region("res");
    (void)in;
    *(void **)(req + 0x0) = alloc_tbl;
    *(void **)(req + 0x200) = spv_if; *(uint32_t *)(req + 0x208) = (uint32_t)mode;
    *(void **)(creq + 0x0) = out;
    for (int a = 3; a < argc; a++) if (apply(argv[a])) { printf("bad arg %s\n", argv[a]); return 2; }
    sigjmp_buf jb; tr_jmp = &jb;
    const char *stage = "create";
    if (sigsetjmp(jb, 1)) { if (!notrace) tr_disarm(); printf("FAULT in %s rip=%s addr=0x%lx\n", stage, where(tr_crash_rip), (unsigned long)tr_crash_addr); dump(1); return 3; }
    if (!notrace) tr_arm(); void *inst = ((void *(*)(void *))look("GLVCreateGLVCompilerInstance"))(req); if (!notrace) tr_disarm();
    printf("[create] inst=%p\n", inst); if (verbose) dump(1); else tr_nlog = 0;
    *(void **)(req + 0x20) = inst;
    if (strstr(stages, "lower")) {
        stage = "lower"; if (!notrace) tr_arm(); int rc = ((int (*)(void *, void *, void *))look("GLVLowerToNVVMIR"))(req, in, out); if (!notrace) tr_disarm();
        printf("[lower] rc=%d out0=%p\n", rc, *(void **)out);
        if (getenv("DUMPOUT")) for (int q = 0; q < 0xc0; q += 8) {
            uint64_t v = *(uint64_t *)(out + q); printf("   out+0x%02x = 0x%016lx", q, (unsigned long)v);
            if (v > 0x10000 && v < 0x7fffffffffff && (v & 7) == 0) { uint32_t *w = (uint32_t *)v; printf("  -> %08x %08x %08x %08x %08x %08x %08x %08x", w[0], w[1], w[2], w[3], w[4], w[5], w[6], w[7]); }
            printf("\n"); } if (verbose) dump(1); else tr_nlog = 0;
    }
    /* post-lower copies: COPY="creq:8<out:20,creq:18<out:28" */
    if (getenv("COPY")) { char *c = strdup(getenv("COPY")), *t = strtok(c, ",");
        for (; t; t = strtok(NULL, ",")) { char dr[32], sr[32]; unsigned dofs, sofs;
            if (sscanf(t, "%31[^:]:%x<%31[^:]:%x", dr, &dofs, sr, &sofs) == 4) *(uint64_t *)(region(dr) + dofs) = *(uint64_t *)(region(sr) + sofs); } }
    if (strstr(stages, "serialize")) {
        stage = "serialize"; size_t len = 0;
        if (!notrace) tr_arm(); char *bc = ((char *(*)(void *, void *, size_t *))look("GLVSerializeModule"))(req, creq, &len); if (!notrace) tr_disarm();
        printf("[serialize] buf=%p len=%zu magic=%02x%02x%02x%02x\n", bc, len, bc ? (uint8_t)bc[0] : 0, bc ? (uint8_t)bc[1] : 0, bc ? (uint8_t)bc[2] : 0, bc ? (uint8_t)bc[3] : 0);
        if (verbose) dump(1); else tr_nlog = 0;
        if (bc && getenv("BCOUT")) { FILE *f = fopen(getenv("BCOUT"), "wb"); fwrite(bc, 1, len, f); fclose(f); }
    }
    if (strstr(stages, "glvc")) { /* GLVSerializeGLVC({req, tag, creq, alloc}, {&blob, &len}) */
        stage = "glvc"; void *a0[4] = { req, (void *)(uintptr_t)(getenv("GLVCTAG") ? strtoull(getenv("GLVCTAG"), 0, 0) : 0), creq, (void *)a_alloc };
        void *a1[2] = { 0, 0 };
        ((void (*)(void *, void *))look("GLVSerializeGLVC"))(a0, a1);
        printf("[glvc] blob=%p len=%lu\n", a1[0], (unsigned long)(uintptr_t)a1[1]);
        if (a1[0] && getenv("GLVCOUT")) { FILE *f = fopen(getenv("GLVCOUT"), "wb"); fwrite(a1[0], 1, (size_t)(uintptr_t)a1[1], f); fclose(f); }
    }
    if (strstr(stages, "reload")) { /* GLVDeserializeGLVC({blob, len}, GLSPIRVC, {req2, creq2}) -> fresh req/creq */
        stage = "reload"; const char *fn = getenv("GLVCIN"); FILE *f = fopen(fn, "rb"); if (!f) { printf("no GLVCIN\n"); return 2; }
        fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET); void *b = malloc(n); if (fread(b, 1, n, f) != (size_t)n) return 2; fclose(f);
        uint8_t *req2 = region("req2"), *creq2 = region("creq2");
        *(void **)(req2 + 0) = alloc_tbl;
        void *a0[2] = { b, (void *)(uintptr_t)n }, *a1[2] = { req2, creq2 };
        int rc = ((int (*)(void *, void *, void *))look("GLVDeserializeGLVC"))(a0, spv_if, a1);
        printf("[reload] rc=%d req2+0=%p req2+0x20=%p mode=%u creq2+0=%p +8=%p +0x10=%u\n", rc, *(void **)req2, *(void **)(req2 + 0x20), *(uint32_t *)(req2 + 0x208), *(void **)creq2, *(void **)(creq2 + 8), *(uint32_t *)(creq2 + 0x10));
        if (rc) return 4;
        *(void **)(req2 + 0) = alloc_tbl; *(void **)(req2 + 0x200) = spv_if; *(uint32_t *)(req2 + 0x208) = (uint32_t)mode;
        req = req2; creq = creq2;
    }
    if (strstr(stages, "compile")) {
        stage = "compile"; if (!notrace) tr_arm(); int rc = ((int (*)(void *, void *, void *))look("GLVCompileNVVMIRToUCode"))(req, creq, res); if (!notrace) tr_disarm();
        printf("[compile] rc=%d res+0x38=%p res+0x40=%u\n", rc, *(void **)(res + 0x38), *(uint32_t *)(res + 0x40));
        if (getenv("DUMPRES")) {
            hexptrs("res", res, 0x60);
            uint8_t *e = *(uint8_t **)(res + 0x38);
            if (e) hexptrs("res[0x38][0]", e, 0x100);
        }
        if (getenv("BCOUT2")) { /* module after compile (needs creq+0x115=1 to keep the lowered output) */
            size_t len = 0; char *bc = ((char *(*)(void *, void *, size_t *))look("GLVSerializeModule"))(req, creq, &len);
            printf("[serialize-post] len=%zu\n", len);
            if (bc) { FILE *f = fopen(getenv("BCOUT2"), "wb"); fwrite(bc, 1, len, f); fclose(f); }
        }
        if (getenv("UCOUT") && *(uint8_t **)res && !memcmp(*(uint8_t **)res, "NVuc", 4)) {
            uint8_t *u = *(uint8_t **)res; uint32_t n = *(uint32_t *)(u + 0x18);
            FILE *f = fopen(getenv("UCOUT"), "wb"); fwrite(u, 1, n, f); fclose(f); printf("[ucode] NVuc %u bytes -> %s\n", n, getenv("UCOUT"));
        }
        if (0) {
            /* entry layout probed with DUMPRES: see README_harness */
            uint8_t *e = *(uint8_t **)(res + 0x38);
            unsigned eo = getenv("UCPTR") ? strtoul(getenv("UCPTR"), 0, 16) : 0, so = getenv("UCLEN") ? strtoul(getenv("UCLEN"), 0, 16) : 8;
            void *p = *(void **)(e + eo); uint32_t n = *(uint32_t *)(e + so);
            if (p && n && n < (64u << 20)) { FILE *f = fopen(getenv("UCOUT"), "wb"); fwrite(p, 1, n, f); fclose(f); printf("[ucode] %u bytes -> %s\n", n, getenv("UCOUT")); }
        }
        dump(1);
    }
    return 0;
}
