/* Iterative probe: call GLVLowerToNVVMIR with traced req/in/out and report every
 * field the real NVIDIA code touches, until the first fault outside our regions. */
#include "trace.h"
#include <dlfcn.h>
#include <setjmp.h>

typedef void *(*lookup_fn)(const char *);
typedef int (*getif_fn)(uint64_t, const uint64_t *, void **);

static const char *where(uint64_t rip) {
    static char b[256]; Dl_info di;
    if (dladdr((void *)rip, &di) && di.dli_fname) {
        const char *n = strrchr(di.dli_fname, '/'); n = n ? n + 1 : di.dli_fname;
        snprintf(b, sizeof b, "%.24s+0x%lx", n, (unsigned long)(rip - (uint64_t)di.dli_fbase));
    } else snprintf(b, sizeof b, "0x%lx", (unsigned long)rip);
    return b;
}
static void dump(void) {
    /* unique (region,off,rw) in first-seen order */
    for (size_t i = 0; i < tr_nlog; i++) {
        int dup = 0;
        for (size_t j = 0; j < i && !dup; j++)
            dup = tr_log[j].region == tr_log[i].region && tr_log[j].off == tr_log[i].off && tr_log[j].write == tr_log[i].write;
        if (!dup) printf("  %-4s %c +0x%03x  %s\n", tr_regions[tr_log[i].region].name, tr_log[i].write ? 'W' : 'R',
                         tr_log[i].off, where(tr_log[i].rip));
    }
}
int main(int argc, char **argv) {
    const char *dir = argc > 1 ? argv[1] : ".";
    int mode = argc > 2 ? atoi(argv[2]) : 3;
    char p[1024];
    snprintf(p, sizeof p, "%s/libnvidia-gpucomp.so.620.70.06", dir);
    void *gc = dlopen(p, RTLD_NOW | RTLD_LOCAL); if (!gc) { puts(dlerror()); return 1; }
    snprintf(p, sizeof p, "%s/libnvidia-glvkspirv.so.620.70.06", dir);
    void *gv = dlopen(p, RTLD_NOW | RTLD_LOCAL); if (!gv) { puts(dlerror()); return 1; }
    lookup_fn look = (lookup_fn)dlsym(gv, "__nvvm_p9Q27wN5qg");
    getif_fn getif = (getif_fn)dlsym(gc, "nvGetCompilerInterface");
    void *spv_if = NULL; const uint64_t k[2] = {1, 1};
    printf("GLSPIRVC rc=%d\n", getif(0x474c535049525643ull, k, &spv_if));

    tr_install();
    uint8_t *req = tr_alloc("req", 0x1000), *in = tr_alloc("in", 0x1000), *out = tr_alloc("out", 0x1000);
    *(void **)(req + 0x200) = spv_if;
    /* extra settings: region:off=val | region:off=@file | region:off=&newregion */
    for (int a = 3; a < argc; a++) {
        char rn[32]; unsigned off; char val[512];
        if (sscanf(argv[a], "%31[^:]:%x=%511s", rn, &off, val) != 3) { printf("bad arg %s\n", argv[a]); return 2; }
        uint8_t *base = NULL;
        for (int i = 0; i < tr_nregions; i++) if (!strcmp(tr_regions[i].name, rn)) base = tr_regions[i].base;
        if (!base) { base = tr_alloc(strdup(rn), 0x1000); }
        if (val[0] == '@') {
            FILE *f = fopen(val + 1, "rb"); if (!f) { perror(val); return 2; }
            fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
            void *buf = malloc(n); fread(buf, 1, n, f); fclose(f);
            *(void **)(base + off) = buf; printf("%s+0x%x = file %s (%ld bytes)\n", rn, off, val + 1, n);
        } else if (val[0] == '&') {
            uint8_t *nb = NULL;
            for (int i = 0; i < tr_nregions; i++) if (!strcmp(tr_regions[i].name, val + 1)) nb = tr_regions[i].base;
            if (!nb) nb = tr_alloc(strdup(val + 1), 0x1000);
            *(void **)(base + off) = nb;
        } else if (val[0] == 's') { *(char **)(base + off) = strdup(val + 1);
        } else if (val[0] == 'd') { *(uint32_t *)(base + off) = (uint32_t)strtoul(val + 1, 0, 0);
        } else if (val[0] == 'b') { *(uint8_t *)(base + off) = (uint8_t)strtoul(val + 1, 0, 0);
        } else { *(uint64_t *)(base + off) = strtoull(val, 0, 0); }
    }
    *(uint32_t *)(req + 0x208) = (uint32_t)mode;

    void *(*create)(void *) = (void *(*)(void *))look("GLVCreateGLVCompilerInstance");
    int (*lower)(void *, void *, void *) = (int (*)(void *, void *, void *))look("GLVLowerToNVVMIR");
    sigjmp_buf jb; tr_jmp = &jb;
    if (sigsetjmp(jb, 1) == 0) {
        tr_arm(); void *inst = create(req); tr_disarm();
        printf("create -> %p\n", inst); dump(); tr_nlog = 0;
        *(void **)(req + 0x20) = inst;
        tr_arm(); int rc = lower(req, in, out); tr_disarm();
        printf("lower rc=%d\n", rc);
    } else {
        tr_disarm();
        printf("FAULT rip=%s addr=0x%lx\n", where(tr_crash_rip), (unsigned long)tr_crash_addr);
    }
    dump();
    return 0;
}
