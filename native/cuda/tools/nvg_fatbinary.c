/* fatbinary for macOS: the command line a CUDA compiler driver (clang -x cuda) runs to pack device code into the
 * image a program registers with the CUDA runtime, carried out by NVIDIA's own libnvfatbin (behind libnvfatbin.dylib).
 *   fatbinary [-64] [-g] --create OUT { --image=profile=sm_NN,file=F | --image3=kind=elf|ptx,sm=NN,file=F }...
 * A file is added as PTX when its kind says so or, without a kind, when it does not start with the ELF magic.
 * NVG_FATBIN_PTX_FILTER=PROGRAM (debugging): each PTX image is replaced by what `PROGRAM FILE` prints, to bisect a
 * kernel that faults on the card by editing the PTX the card's JIT compiler receives. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "nvg_ptx_host.h"
int nvFatbinCreate(void **, const char **, size_t); int nvFatbinDestroy(void **); const char *nvFatbinGetErrorString(int);
int nvFatbinAddPTX(void *, const char *, size_t, const char *, const char *, const char *);
int nvFatbinAddCubin(void *, const void *, size_t, const char *, const char *);
int nvFatbinSize(void *, size_t *); int nvFatbinGet(void *, void *);
static char *slurp(const char *path, size_t *n)
{
    FILE *f = fopen(path, "rb"); if (!f) return NULL;
    char *b = NULL; size_t cap = 0, len = 0;
    for (;;) { if (len + 65536 + 1 > cap) { cap = cap ? cap * 2 : 1 << 20; char *nb = realloc(b, cap); if (!nb) { free(b); fclose(f); return NULL; } b = nb; }
        size_t r = fread(b + len, 1, 65536, f); len += r; if (r < 65536) break; }
    fclose(f); b[len] = 0; *n = len; return b;
}
static int field(const char *spec, const char *key, char *out, size_t cap)
{
    size_t kl = strlen(key);
    for (const char *p = spec; p && *p; p = strchr(p, ',') ? strchr(p, ',') + 1 : NULL)
        if (!strncmp(p, key, kl) && p[kl] == '=') { const char *v = p + kl + 1; size_t n = !strcmp(key, "file") ? strlen(v) : strcspn(v, ","); if (n >= cap) return -1; memcpy(out, v, n); out[n] = 0; return 0; }
    return -1;
}
int main(int argc, char **argv)
{
    setenv("NVG_OFFLINE_COMPILE", "1", 0);   /* compiling is CPU work: no card or xnu-nvg kernel needed (e.g. a CI Mac) */
    const char *out = NULL; void *h = NULL; int images = 0, e;
    const char *copts[] = { "-64", "-cuda", "-host=linux" };   /* the registration ABI of the runtime that loads it (libcudart.so.12) */
    for (int i = 1; i < argc; i++) if (!strcmp(argv[i], "--version")) { printf("fatbinary: NVIDIA libnvfatbin through xnu-nvg\n"); return 0; }
    if ((e = nvFatbinCreate(&h, copts, 3))) { fprintf(stderr, "fatbinary: nvFatbinCreate = %d (%s)\n", e, e == 100 ? "the xnu-nvg runtime is not available; see above" : nvFatbinGetErrorString(e)); return 1; }
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i];
        if (!strcmp(a, "--create") && i + 1 < argc) { out = argv[++i]; continue; }
        if (!strncmp(a, "--create=", 9)) { out = a + 9; continue; }
        const char *spec = !strncmp(a, "--image=", 8) ? a + 8 : !strncmp(a, "--image3=", 9) ? a + 9 : NULL;
        if (!spec) continue;   /* -64, -32, -g, --cuda, --host: nothing to pass on */
        char file[4096], sm[32] = "", kind[16] = "", prof[32] = "";
        if (field(spec, "file", file, sizeof file)) { fprintf(stderr, "fatbinary: no file in %s\n", a); return 1; }
        (void)field(spec, "sm", sm, sizeof sm); (void)field(spec, "kind", kind, sizeof kind);
        if (!sm[0] && !field(spec, "profile", prof, sizeof prof)) snprintf(sm, sizeof sm, "%s", !strncmp(prof, "sm_", 3) ? prof + 3 : !strncmp(prof, "compute_", 8) ? prof + 8 : prof);
        if (!sm[0]) { fprintf(stderr, "fatbinary: no architecture in %s\n", a); return 1; }
        size_t n = 0; char *data = slurp(file, &n);
        if (!data) { fprintf(stderr, "fatbinary: cannot read %s\n", file); return 1; }
        const int ptx = kind[0] ? !strcmp(kind, "ptx") : !(n >= 4 && !memcmp(data, "\177ELF", 4));
        const char *flt = getenv("NVG_FATBIN_PTX_FILTER");   /* debugging aid: `FILTER FILE` prints the PTX to pack instead of FILE's */
        if (ptx && flt && flt[0]) {
            char cmd[8300], tmp[4200]; snprintf(tmp, sizeof tmp, "%s.nvgflt", out ? out : file); snprintf(cmd, sizeof cmd, "'%s' '%s' > '%s'", flt, file, tmp);
            if (system(cmd)) { fprintf(stderr, "fatbinary: the PTX filter failed: %s\n", cmd); return 1; }
            free(data); if (!(data = slurp(tmp, &n))) { fprintf(stderr, "fatbinary: cannot read %s\n", tmp); return 1; }
            remove(tmp);
        }
        if (ptx) ptx_drop_host_tables(data, n);
        e = ptx ? nvFatbinAddPTX(h, data, n + 1, sm, file, NULL) : nvFatbinAddCubin(h, data, n, sm, file);
        if (e) { fprintf(stderr, "fatbinary: %s (sm_%s, %s) refused: %d (%s)\n", file, sm, ptx ? "PTX" : "cubin", e, nvFatbinGetErrorString(e)); return 1; }
        free(data); images++;
    }
    if (!out || !images) { fprintf(stderr, "fatbinary: need --create OUT and at least one --image\n"); return 1; }
    size_t size = 0; void *buf = NULL;
    if ((e = nvFatbinSize(h, &size)) || !size || !(buf = malloc(size)) || (e = nvFatbinGet(h, buf))) { fprintf(stderr, "fatbinary: no image: %d (%s)\n", e, nvFatbinGetErrorString(e)); return 1; }
    FILE *f = fopen(out, "wb");
    if (!f || fwrite(buf, 1, size, f) != size || fclose(f)) { fprintf(stderr, "fatbinary: cannot write %s\n", out); return 1; }
    (void)nvFatbinDestroy(&h); free(buf);
    return 0;
}
