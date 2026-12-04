/* CPU test of air2nvvm_hook with NVIDIA's unmodified 620.70.06 libraries (Linux): the call order the ICD uses,
 * GLVCreateGLVCompilerInstance -> GLVLowerToNVVMIR -> GLVCompileNVVMIRToUCode, all fetched through the hooked
 * __nvvm_p9Q27wN5qg. No GPU is involved; this checks the hook's capture, splice and substitution on the real compiler.
 * usage: test_hook_cpu <lib dir> <hook.so> <shader.spv> <entry> <model> [<creq+0x10 sm>]
 *        (NVG_AIR2NVVM_* in the environment as for the loader; result NVuc saved by the hook when NVG_AIR2NVVM_DIR is set) */
#include <dlfcn.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef void *(*lookup_fn)(const char *);
typedef int (*getif_fn)(uint64_t, const uint64_t *, void **);
static void *a_alloc(void *c, size_t n) { (void)c; return malloc(n); }
static void a_free(void *c, void *p) { (void)c; free(p); }
static void *alloc_tbl[16] = { (void *)a_alloc, (void *)a_free };

int main(int argc, char **argv) {
    if (argc < 6) { fprintf(stderr, "usage: %s <lib dir> <hook.so> <spv> <entry> <model> [sm]\n", argv[0]); return 2; }
    char p[1024];
    snprintf(p, sizeof p, "%s/libnvidia-gpucomp.so.620.70.06", argv[1]); void *gc = dlopen(p, RTLD_NOW | RTLD_LOCAL);
    snprintf(p, sizeof p, "%s/libnvidia-glvkspirv.so.620.70.06", argv[1]); void *gv = dlopen(p, RTLD_NOW | RTLD_LOCAL);
    void *hk = dlopen(argv[2], RTLD_NOW | RTLD_LOCAL);
    if (!gc || !gv || !hk) { fprintf(stderr, "%s\n", dlerror()); return 1; }
    int (*ip)(const char *, const char *, uintptr_t, uintptr_t *) = (int (*)(const char *, const char *, uintptr_t, uintptr_t *))dlsym(hk, "nvg_interpose_v1");
    uintptr_t real = (uintptr_t)dlsym(gv, "__nvvm_p9Q27wN5qg"), rep = 0;
    if (!ip || !real || ip("libnvidia-glvkspirv.so.620.70.06", "__nvvm_p9Q27wN5qg", real, &rep) || !rep) { fprintf(stderr, "interpose refused\n"); return 1; }
    uintptr_t other = 1; ip("libnvidia-glvkspirv.so.620.70.06", "_nv002nvvm", real, &other);
    if (other) { fprintf(stderr, "hook replaced an export it should leave alone\n"); return 1; }
    lookup_fn look = (lookup_fn)rep;
    void *spv_if = NULL; const uint64_t k[2] = {1, 1};
    ((getif_fn)dlsym(gc, "nvGetCompilerInterface"))(0x474c535049525643ull, k, &spv_if);
    FILE *f = fopen(argv[3], "rb"); if (!f) return 1;
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET); void *spv = malloc(n);
    if (fread(spv, 1, n, f) != (size_t)n) return 1; fclose(f);
    uint8_t *req = calloc(1, 0x2000), *in = calloc(1, 0x2000), *out = calloc(1, 0x2000), *creq = calloc(1, 0x2000), *res = calloc(1, 0x2000);
    *(void **)req = alloc_tbl; *(void **)(req + 0x200) = spv_if; *(uint32_t *)(req + 0x208) = 3;
    /* TEST_DRIVER_MODE=1: lower and compile the driver's way (SOLID partial, mode 1, as the ICD's requests carry) */
    if (getenv("TEST_DRIVER_MODE")) *(uint32_t *)(req + 0x208) = (uint32_t)strtoul(getenv("TEST_DRIVER_MODE"), 0, 0);
    *(void **)creq = out; *(uint32_t *)(creq + 0x10) = argc > 6 ? (uint32_t)strtoul(argv[6], 0, 0) : 1200;
    *(void **)in = spv; *(uint64_t *)(in + 8) = (uint64_t)n; *(char **)(in + 0x70) = argv[4]; *(uint32_t *)(in + 0x78) = (uint32_t)atoi(argv[5]);
    uint8_t *lay = calloc(1, 0x188); *(uint32_t *)(lay + 4) = 2;   /* descriptor layout: 2 sets x 700 bindings, as the probe's L2:700 */
    for (int i = 0; i < 2; i++) { *(uint32_t *)(lay + 8 + 4 * i) = 700; *(void **)(lay + 0x88 + 8 * i) = calloc(700, 0x90); }
    *(void **)(in + 0x48) = lay;
    void *inst = ((void *(*)(void *))look("GLVCreateGLVCompilerInstance"))(req);
    *(void **)(req + 0x20) = inst;
    int rc = ((int (*)(void *, void *, void *))look("GLVLowerToNVVMIR"))(req, in, out);
    printf("lower rc=%d\n", rc); if (rc) return 3;
    *(uint64_t *)(creq + 8) = *(uint64_t *)(out + 0x20);
    rc = ((int (*)(void *, void *, void *))look("GLVCompileNVVMIRToUCode"))(req, creq, res);
    uint8_t *u = *(uint8_t **)res;
    printf("compile rc=%d nvuc=%s bytes=%u\n", rc, u && !memcmp(u, "NVuc", 4) ? "yes" : "no", u ? *(uint32_t *)(u + 0x18) : 0);
    return rc ? 4 : 0;
}
