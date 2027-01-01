/* Stage 145: in-process executor of the reviewed five-module link manifest.
 *
 * inproc_manifest.py runs the Python worker's reviewed resolution rules and
 * records every non-RELATIVE relocation symbolically. This file maps the same
 * vendor ELF images inside an ordinary macOS process, re-derives each
 * relocation from the ELF tables and applies it only when the manifest
 * describes the identical (target, type, addend, symbol). Any difference, an
 * unknown kind, a hash mismatch or a W+X page refuses the whole load before any
 * vendor instruction runs. Nothing is retried, stubbed or faked.
 *
 * The binding targets are the same native bridges the worker validated
 * (libnvg_abi.dylib, libnvg_tls.dylib), loaded next to this library. */
#define _DARWIN_C_SOURCE
#include "nvg_inproc.h"
#include "../nvg_root.h"
#include "nvg_span.h"
#include "nvg_sha256.h"
#include <CommonCrypto/CommonDigest.h>
#include <dlfcn.h>
#include <errno.h>
#include <mach/mach.h>
#include <fcntl.h>
#include <limits.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <mach-o/loader.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include "../nvg_note.h"

#define MAXMOD 8
#define MAXLOAD 16
#define MAXPROT 64
#define MAXPROV 8
#define PAGE 4096u

struct reloc { uint64_t dst; uint32_t type; int64_t addend; char kind; char sym[256]; char arg[96]; uint64_t a, b; };
struct expo { char name[256]; uint64_t value, size, record; };
struct prov_entry { char name[64]; char version[24]; char kind; char target[64]; };
struct module {
    unsigned id; char name[64], soname[64], sha[65];
    uint64_t span, init, dyn, phnum, tls_va, tls_filesz, tls_memsz, tls_align;
    uint64_t init_array, init_count;   /* Stage 149: DT_INIT_ARRAY of an optional module (manifest line Y) */
    unsigned ndep, dep[8]; char depsha[8][65];   /* optional modules this one's DT_NEEDED names (manifest line N), mapped first */
    unsigned char phdr[56 * 32];
    unsigned nload; struct { uint64_t va, memsz, off, filesz; unsigned flags; } load[MAXLOAD];
    unsigned nprot; struct { uint64_t off, size; unsigned prot, written; } prot[MAXPROT];   /* written: a relocation falls in it */
    struct reloc *rel; size_t nrel, caprel;
    uint64_t count, relative;
    struct expo *exp; size_t nexp, capexp;
    struct prov_entry vexp[8]; unsigned nvexp;   /* optional module only: names it resolves with dlvsym (V lines) */
    unsigned char *base;
    /* B2: the module's ELF inside a signed Mach-O (<name>.nvgx, tools/nvg_elfsign.sh): its executable ranges are then
     * mapped from that file, whose pages the kernel checks against the signature, instead of anonymous memory made
     * executable (refused with AMFI on in hardened and platform processes). A plain ELF that may run from its own file
     * (runs_from_file) goes the same way, with woff 0. wfd -1: a copy in anonymous memory. */
    int wfd; uint64_t woff; const unsigned char *wraw; size_t wlen;
};
struct provider { unsigned slot; char name[32]; struct prov_entry *e; size_t n, cap; };

static struct {
    unsigned nmod; struct module mod[MAXMOD];
    unsigned nprov; struct provider prov[MAXPROV];
    unsigned icd_module; uint64_t gipa_off, negotiate_off;
    char sha[65], driver[32];
    void *abi, *tls;
    char log[4096]; size_t loglen;
} M;

/* Stage 146: optional modules (libcuda.so.1, libnvidia-rtcore), each described by its own manifest
 * bound to the base manifest's SHA-256, registered with the link bridge as deferred before the
 * namespace freezes and mapped only when the vendor closure dlopen()s it. Ids are fixed: they are the
 * link ids and the TLS ids. */
#define NOPT 58u
static const struct { unsigned id; const char *stem; } OSPEC[NOPT] = { { 32u, "libcuda" }, { 33u, "rtcore" }, { 34u, "ptxjit" },
                                                                        { 35u, "ngx" }, { 36u, "dlss" }, { 38u, "ngxprobe" },
                                                                        { 39u, "dlssd" }, { 40u, "dlssg" }, { 41u, "builtindlssd" },
                                                                        { 42u, "optix" },     /* libnvoptix.so.1 (OptiX; it dlopen()s rtcore and libcuda itself) */
                                                                        { 43u, "cudart" },
                                                                        { 44u, "nvrtc" }, { 45u, "nvrtcbuiltins" },
                                                                        { 46u, "cublas" }, { 47u, "cublaslt" },
                                                                        { 48u, "nvml" }, { 49u, "nvfatbin" }, { 50u, "nvjitlink" },
                                                                        { 51u, "cufft" }, { 52u, "cufftw" }, { 53u, "curand" }, { 54u, "cusparse" },
                                                                        { 55u, "cusolver" }, { 56u, "cusolvermg" }, { 57u, "nppc" }, { 58u, "nppial" },
                                                                        { 59u, "nppicc" }, { 60u, "nppidei" }, { 61u, "nppif" }, { 62u, "nppig" },
                                                                        { 63u, "nppim" }, { 64u, "nppist" }, { 65u, "nppisu" }, { 66u, "nppitc" },
                                                                        { 67u, "npps" }, { 68u, "nvjpeg" }, { 69u, "cudnn" }, { 70u, "cudnngraph" },
                                                                        { 71u, "cudnnops" }, { 72u, "cudnncnn" }, { 73u, "cudnnadv" }, { 74u, "cudnnext" },
                                                                        { 75u, "cudnnprecompiled" }, { 76u, "cudnnrtc" }, { 77u, "cudnntensorir" },
                                                                        { 78u, "cudnnheuristic" }, { 79u, "stdcxx" }, { 80u, "gccs" }, { 81u, "zlib" },
                                                                        { 82u, "cupti" }, { 83u, "nvpresent" }, { 84u, "nvapi" },   /* NvAPI: voltage and V/F reads */
                                                                        { 89u, "cuvid" }, { 90u, "nvenc" }, { 91u, "opticalflow" },   /* NVDEC, NVENC, NvOF */
                                                                        { 92u, "opencl" }, { 93u, "ocl" }, { 94u, "nvvm" } };   /* NVIDIA's OpenCL ICD and its ICD loader */   /* NVIDIA's libnvidia-ml.so.1; replaces our own NVML (id 37) unless NVG_NVML=own */  /* libcudart.so.12 (CUDA toolkit runtime; it dlopen()s libcuda) */
static struct module OPTM[NOPT];
static struct { int state, read; char manifest[PATH_MAX], sha[65], error[512]; double load_ms; unsigned triggers; } OS[NOPT];   /* 0 absent 1 deferred 2 loaded 3 refused 4 disabled; read: the whole manifest, not its head only */
static const char *_Atomic g_want;   /* the library the program asked for first (nvg_inproc_load_for) */
/* Stage 149: xnu-nvg's own NVML (native/nvml/libnvg_nvml.dylib), a host module with no ELF image. The guest sees it as
 * libnvidia-ml.so.1 (link id 37) from its first dlopen of that name: the dylib is loaded then, its RM backend gets the
 * guest RM entry points of libnvg_abi, and its exports are published under id 37. Same states as the ELF slots. */
#define NVML_ID 37u
static struct { int state; char path[PATH_MAX], sha[65], error[512]; double load_ms; unsigned triggers; void *dl; } NV;
static char g_error[512];
static _Thread_local char *t_error;   /* where this thread's refusal is written, when not in g_error */
static char g_dir[PATH_MAX], g_manifest[PATH_MAX];
static void set_error(const char *fmt, ...) {
    va_list ap; va_start(ap, fmt); vsnprintf(t_error ? t_error : g_error, sizeof g_error, fmt, ap); va_end(ap);
}
const char *nvg_inproc_error(void) { return g_error; }
const char *nvg_inproc_driver_dir(void)
{
    static char real[PATH_MAX];
    if (!g_dir[0]) return NULL;
    return realpath(g_dir, real) ? real : g_dir;
}
#define REFUSE(...) do { set_error(__VA_ARGS__); return -1; } while (0)

static void note(const char *fmt, ...) {
    va_list ap; va_start(ap, fmt);
    char line[512]; int n = vsnprintf(line, sizeof line, fmt, ap); va_end(ap);
    if (n < 0) return;
    fprintf(stderr, "NVG_INPROC %s\n", line);   /* on stderr when asked for; a refusal, in the system's log (nvg_note.h) */
}

/* ---------- manifest ---------- */
static int hexbytes(const char *h, unsigned char *out, size_t cap, size_t *len) {
    size_t n = strlen(h);
    if (n % 2 || n / 2 > cap) return -1;
    for (size_t i = 0; i < n / 2; i++) { unsigned v; if (sscanf(h + 2 * i, "%2x", &v) != 1) return -1; out[i] = (unsigned char)v; }
    *len = n / 2; return 0;
}
static struct module *module_by_id(unsigned id) {
    for (unsigned i = 0; i < M.nmod; i++) if (M.mod[i].id == id) return &M.mod[i];
    for (unsigned k = 0; id && k < NOPT; k++) if (OPTM[k].id == id) return &OPTM[k];
    return NULL;
}
static int cmp_rel(const void *a, const void *b) {
    const struct reloc *x = a, *y = b; return x->dst < y->dst ? -1 : x->dst > y->dst;
}
static int parse_manifest(const char *path, int slot, int head) {   /* slot < 0: the base manifest. head: no more than an optional one's NVGO and M lines */
    int optional = slot >= 0; unsigned want = optional ? OSPEC[slot].id : 0;
    FILE *f = fopen(path, "r");
    if (!f) REFUSE("manifest %s: %s", path, strerror(errno));
    CC_SHA256_CTX h; CC_SHA256_Init(&h);
    char *line = NULL; size_t cap = 0; ssize_t n; int ended = 0, lineno = 0;
    while ((n = getline(&line, &cap, f)) > 0) {
        lineno++;
        if (!strncmp(line, "END ", 4)) {
            unsigned char d[32]; CC_SHA256_Final(d, &h);
            char hex[65]; for (int i = 0; i < 32; i++) snprintf(hex + 2 * i, 3, "%02x", d[i]);
            char want[80]; if (sscanf(line + 4, "%79s", want) != 1 || strcmp(want, hex)) { fclose(f); free(line); REFUSE("manifest digest mismatch"); }
            snprintf(optional ? OS[slot].sha : M.sha, sizeof M.sha, "%s", hex); ended = 1; break;
        }
        CC_SHA256_Update(&h, line, (CC_LONG)n);
        if (line[n - 1] == '\n') line[n - 1] = 0;
        char t[8]; if (sscanf(line, "%7s", t) != 1) continue;
        unsigned id; struct module *m;
        if (optional) {   /* only the header and lines of this slot's module; never a base module, provider or ICD line */
            if (!strcmp(t, "NVGO")) {
                unsigned fmt, nm; char drv[32], base[80];
                if (lineno != 1 || sscanf(line, "NVGO %u %31s %79s %u", &fmt, drv, base, &nm) != 4 || fmt != 1 || nm != want || strcmp(drv, M.driver) || strcmp(base, M.sha)) goto bad;
                continue;
            }
            if (lineno == 1 || !strchr("MPLXRCEVYN", t[0]) || t[1] || sscanf(line + 2, "%u", &id) != 1 || id != want) goto bad;
            if (t[0] == 'M') {
                m = &OPTM[slot]; if (m->id) goto bad;
                if (sscanf(line, "M %u %63s %63s %64s %llu %llu %llu %llu %llu %llu %llu %llu", &m->id, m->name, m->soname, m->sha,
                           (unsigned long long *)&m->span, (unsigned long long *)&m->init, (unsigned long long *)&m->dyn, (unsigned long long *)&m->phnum,
                           (unsigned long long *)&m->tls_va, (unsigned long long *)&m->tls_filesz, (unsigned long long *)&m->tls_memsz,
                           (unsigned long long *)&m->tls_align) != 12) goto bad;
                if (m->id != want || !m->span || m->span % PAGE || m->span > (2048ull << 20) || m->phnum > 32 ||   /* cuBLAS's libcublasLt spans 750 MiB */
                    (m->tls_memsz && (m->tls_va + m->tls_filesz > m->span || !m->tls_align || (m->tls_align & (m->tls_align - 1))))) goto bad;
                if (head) { fclose(f); free(line); return 0; }
                continue;
            }
            if (OPTM[slot].id != want) goto bad;
            if (t[0] == 'Y') {   /* Y id va count: DT_INIT_ARRAY, each slot a RELATIVE relocation into the module's code */
                m = &OPTM[slot]; unsigned long long va, n;
                if (m->init_count || sscanf(line, "Y %u %llu %llu", &id, &va, &n) != 3 || !n || n > 65536 || va % 8 || !nvg_in_span(va, 8 * n, m->span)) goto bad;
                m->init_array = va; m->init_count = n; continue;
            }
            if (t[0] == 'N') {   /* N id dep sha256: another optional module this one's imports bind to (its DT_NEEDED) */
                m = &OPTM[slot]; unsigned dep; char sha[80];
                if (m->ndep >= 8 || sscanf(line, "N %u %u %79s", &id, &dep, sha) != 3 || strlen(sha) != 64 || dep == want) goto bad;
                unsigned kd = 0; while (kd < NOPT && OSPEC[kd].id != dep) kd++;
                if (kd == NOPT) goto bad;
                m->dep[m->ndep] = dep; snprintf(m->depsha[m->ndep], 65, "%s", sha); m->ndep++; continue;
            }
            if (t[0] == 'V') {   /* V id name version N target: a reviewed bridge the module finds with dlvsym(RTLD_DEFAULT) */
                m = &OPTM[slot]; struct prov_entry e = {0}; char kind[4];
                if (m->nvexp >= sizeof m->vexp / sizeof m->vexp[0] ||
                    sscanf(line, "V %u %63s %23s %3s %63s", &id, e.name, e.version, kind, e.target) != 5 || strcmp(kind, "N")) goto bad;
                e.kind = 'N'; m->vexp[m->nvexp++] = e; continue;
            }
        }
        if (optional && (!strcmp(t, "M") || !strcmp(t, "NVGM") || !strcmp(t, "Q") || !strcmp(t, "A") || !strcmp(t, "ICD"))) goto bad;
        if (!strcmp(t, "NVGM")) {
            unsigned fmt, nm; if (sscanf(line, "NVGM %u %31s %u", &fmt, M.driver, &nm) != 3 || fmt != 1 || nm == 0 || nm > MAXMOD) goto bad;
        } else if (!strcmp(t, "M")) {
            if (M.nmod >= MAXMOD) goto bad;
            m = &M.mod[M.nmod];
            if (sscanf(line, "M %u %63s %63s %64s %llu %llu %llu %llu %llu %llu %llu %llu", &m->id, m->name, m->soname, m->sha,
                       (unsigned long long *)&m->span, (unsigned long long *)&m->init, (unsigned long long *)&m->dyn, (unsigned long long *)&m->phnum,
                       (unsigned long long *)&m->tls_va, (unsigned long long *)&m->tls_filesz, (unsigned long long *)&m->tls_memsz,
                       (unsigned long long *)&m->tls_align) != 12) goto bad;
            if (m->id != M.nmod + 1 || !m->span || m->span % PAGE || m->span > (512ull << 20) || m->phnum > 32) goto bad;
            M.nmod++;
        } else if (!strcmp(t, "P")) {
            char hex[56 * 32 * 2 + 1]; size_t len;
            if (sscanf(line, "P %u %3584s", &id, hex) != 2 || !(m = module_by_id(id)) || hexbytes(hex, m->phdr, sizeof m->phdr, &len) || len != m->phnum * 56) goto bad;
        } else if (!strcmp(t, "L")) {
            unsigned long long va, ms, off, fs; unsigned fl;
            if (sscanf(line, "L %u %llu %llu %llu %llu %u", &id, &va, &ms, &off, &fs, &fl) != 6 || !(m = module_by_id(id)) || m->nload >= MAXLOAD) goto bad;
            if (fs > ms || !nvg_in_span(va, ms, m->span)) goto bad;
            m->load[m->nload].va = va; m->load[m->nload].memsz = ms; m->load[m->nload].off = off; m->load[m->nload].filesz = fs; m->load[m->nload].flags = fl; m->nload++;
        } else if (!strcmp(t, "X")) {
            unsigned long long off, size; unsigned prot;
            if (sscanf(line, "X %u %llu %llu %u", &id, &off, &size, &prot) != 4 || !(m = module_by_id(id)) || m->nprot >= MAXPROT) goto bad;
            if (off % PAGE || size % PAGE || !nvg_in_span(off, size, m->span) || (prot & 6) == 6 || prot > 7) goto bad;   /* never W+X */
            m->prot[m->nprot].off = off; m->prot[m->nprot].size = size; m->prot[m->nprot].prot = prot; m->nprot++;
        } else if (!strcmp(t, "R")) {
            struct reloc r = {0}; long long add; unsigned long long dst;
            char kind[4];
            if (sscanf(line, "R %u %llu %u %lld %255s %3s %95[^\n]", &id, &dst, &r.type, &add, r.sym, kind, r.arg) != 7 || !(m = module_by_id(id))) goto bad;
            r.dst = dst; r.addend = add; r.kind = kind[0];
            if (kind[1] || !strchr("INHSZDOT", r.kind) || !nvg_in_span(dst, 8, m->span) || dst % 8) goto bad;
            if (r.kind == 'I') { unsigned long long a, b; if (sscanf(r.arg, "%llu %llu", &a, &b) != 2) goto bad; r.a = a; r.b = b; }
            else if (r.kind == 'S' || r.kind == 'D' || r.kind == 'O' || r.kind == 'Z' || r.kind == 'T') { unsigned long long a; if (sscanf(r.arg, "%llu", &a) != 1) goto bad; r.a = a; }
            if (m->nrel == m->caprel) { m->caprel = m->caprel ? 2 * m->caprel : 256; m->rel = realloc(m->rel, m->caprel * sizeof *m->rel); if (!m->rel) goto bad; }
            m->rel[m->nrel++] = r;
        } else if (!strcmp(t, "C")) {
            unsigned long long c, r;
            if (sscanf(line, "C %u %llu %llu", &id, &c, &r) != 3 || !(m = module_by_id(id))) goto bad;
            m->count = c; m->relative = r;
        } else if (!strcmp(t, "E")) {
            struct expo e = {0}; unsigned long long v, s, rec;
            if (sscanf(line, "E %u %255s %llu %llu %llu", &id, e.name, &v, &s, &rec) != 5 || !(m = module_by_id(id))) goto bad;
            e.value = v; e.size = s; e.record = rec;
            if (v >= m->span || !nvg_in_span(rec, 24, m->span)) goto bad;
            if (m->nexp == m->capexp) { m->capexp = m->capexp ? 2 * m->capexp : 32; m->exp = realloc(m->exp, m->capexp * sizeof *m->exp); if (!m->exp) goto bad; }
            m->exp[m->nexp++] = e;
        } else if (!strcmp(t, "Q")) {
            if (M.nprov >= MAXPROV) goto bad;
            struct provider *p = &M.prov[M.nprov];
            if (sscanf(line, "Q %u %31s", &p->slot, p->name) != 2) goto bad;
            M.nprov++;
        } else if (!strcmp(t, "A")) {
            unsigned slot; struct prov_entry e = {0}; char kind[4];
            if (sscanf(line, "A %u %63s %23s %3s %63s", &slot, e.name, e.version, kind, e.target) != 5) goto bad;
            e.kind = kind[0];
            struct provider *p = NULL;
            for (unsigned i = 0; i < M.nprov; i++) if (M.prov[i].slot == slot) p = &M.prov[i];
            if (!p || kind[1] || !strchr("NHS", e.kind)) goto bad;
            if (!strcmp(e.version, "-")) e.version[0] = 0;
            if (p->n == p->cap) { p->cap = p->cap ? 2 * p->cap : 64; p->e = realloc(p->e, p->cap * sizeof *p->e); if (!p->e) goto bad; }
            p->e[p->n++] = e;
        } else if (!strcmp(t, "ICD")) {
            unsigned long long g, ng;
            if (sscanf(line, "ICD %u %llu %llu", &M.icd_module, &g, &ng) != 3) goto bad;
            M.gipa_off = g; M.negotiate_off = ng;
        } else goto bad;
        continue;
    bad:
        set_error("manifest line %d refused: %.120s", lineno, line);
        fclose(f); free(line);
        return -1;
    }
    fclose(f); free(line);
    if (optional) {
        struct module *o = &OPTM[slot];
        if (!ended || o->id != want || !o->nload || !o->count) REFUSE("optional manifest incomplete");
        qsort(o->rel, o->nrel, sizeof(struct reloc), cmp_rel);
        return 0;
    }
    if (!ended || !M.nmod || !M.icd_module || !module_by_id(M.icd_module)) REFUSE("manifest incomplete");
    for (unsigned i = 0; i < M.nmod; i++) qsort(M.mod[i].rel, M.mod[i].nrel, sizeof(struct reloc), cmp_rel);
    return 0;
}

/* ---------- mapping ---------- */
/* Whether a file without a signature may be mapped and run, as an ELF loader does, instead of a copy of it. Only when root
 * alone can write it: its bytes are checked once, and read again from it whenever a page of them is needed. And not in a
 * process whose pages of code the kernel checks (hardened runtime, library validation, Apple's own): there as always. */
static int runs_from_file(const struct stat *st) {
    uint32_t cs = 0;
    return st->st_uid == 0 && !(st->st_mode & (S_IWGRP | S_IWOTH)) && !csops(getpid(), 0 /* CS_OPS_STATUS */, &cs, sizeof cs) &&
           !(cs & 0x13310u /* CS_FORCED_LV, CS_HARD, CS_KILL, CS_ENFORCEMENT, CS_REQUIRE_LV, CS_RUNTIME */);
}
/* keep: where the descriptor of a file that runs_from_file() is left open; -1 for any other */
static int file_sha256(const char *path, char out[65], unsigned char **data, size_t *len, int *keep) {
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) REFUSE("open %s: %s", path, strerror(errno));
    struct stat st;
    if (fstat(fd, &st) || !S_ISREG(st.st_mode) || st.st_size <= 0 || st.st_size > (2048ll << 20)) { close(fd); REFUSE("stat %s", path); }
    void *p = mmap(NULL, (size_t)st.st_size, PROT_READ, MAP_PRIVATE, fd, 0);
    int e = errno;
    if (keep) *keep = p != MAP_FAILED && runs_from_file(&st) ? fd : -1;
    if (!keep || *keep < 0) close(fd);
    if (p == MAP_FAILED) REFUSE("map %s: %s", path, strerror(e));
    unsigned char d[32]; nvg_sha256(p, (size_t)st.st_size, d);
    for (int i = 0; i < 32; i++) snprintf(out + 2 * i, 3, "%02x", d[i]);
    if (data) { *data = p; *len = (size_t)st.st_size; } else munmap(p, (size_t)st.st_size);
    return 0;
}
/* B2: <name>.nvgx, a Mach-O whose __TEXT,__nvg_elf section is the module's ELF byte for byte (page aligned), signed
 * (codesign). 0 with the ELF's bytes in *elf and *elfn and the signature registered with the kernel (F_ADDFILESIGS_RETURN);
 * 1 when there is no wrapper; -1 when there is one that cannot be used (its reason noted: the plain ELF is used). */
static int wrapper_open(struct module *m, const unsigned char **elf, size_t *elfn) {
    char path[PATH_MAX];
    const char *off = getenv("NVG_ELF_SIGNED");
    m->wfd = -1;
    if (off && !strcmp(off, "0")) return 1;
    if (snprintf(path, sizeof path, "%s/%s.nvgx", g_dir, m->name) >= (int)sizeof path) return 1;
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return 1;
    struct stat st;
    if (fstat(fd, &st) || !S_ISREG(st.st_mode) || st.st_size < (off_t)sizeof(struct mach_header_64) || st.st_size > (640ll << 20)) {
        close(fd); note("REFUSED %s.nvgx: not a regular file of a sane size: plain ELF", m->name); return -1;
    }
    size_t len = (size_t)st.st_size;
    const unsigned char *raw = mmap(NULL, len, PROT_READ, MAP_PRIVATE, fd, 0);
    if (raw == MAP_FAILED) { close(fd); note("REFUSED %s.nvgx: map: %s: plain ELF", m->name, strerror(errno)); return -1; }
    const struct mach_header_64 *h = (const void *)raw;
    uint64_t so = 0, sn = 0, cso = 0, csn = 0;
    const char *why = NULL;
    if (h->magic != MH_MAGIC_64 || h->cputype != CPU_TYPE_X86_64 || sizeof *h + (uint64_t)h->sizeofcmds > len) why = "not an x86_64 Mach-O";
    for (uint32_t i = 0, at = sizeof *h; !why && i < h->ncmds; i++) {
        const struct load_command *lc = (const void *)(raw + at);
        if (at + 8ull > sizeof *h + h->sizeofcmds || lc->cmdsize < 8 || at + (uint64_t)lc->cmdsize > sizeof *h + h->sizeofcmds) { why = "load commands"; break; }
        if (lc->cmd == LC_SEGMENT_64 && lc->cmdsize >= sizeof(struct segment_command_64)) {
            const struct segment_command_64 *sg = (const void *)lc;
            const struct section_64 *sc = (const void *)(sg + 1);
            for (uint32_t k = 0; k < sg->nsects && (uint64_t)(k + 1) * sizeof *sc + sizeof *sg <= lc->cmdsize; k++)
                if (!strncmp(sc[k].sectname, "__nvg_elf", 16) && !strncmp(sc[k].segname, "__TEXT", 16)) { so = sc[k].offset; sn = sc[k].size; }
        } else if (lc->cmd == LC_CODE_SIGNATURE && lc->cmdsize >= sizeof(struct linkedit_data_command)) {
            const struct linkedit_data_command *cs = (const void *)lc;
            cso = cs->dataoff; csn = cs->datasize;
        }
        at += lc->cmdsize;
    }
    if (!why && (!sn || so % 4096 || so + sn > len)) why = "no page-aligned __TEXT,__nvg_elf";
    if (!why && (!csn || cso + csn > len)) why = "not signed (no LC_CODE_SIGNATURE)";
    if (!why) {
        fsignatures_t fs = { .fs_file_start = 0, .fs_blob_start = (void *)(uintptr_t)cso, .fs_blob_size = (size_t)csn };
        if (fcntl(fd, F_ADDFILESIGS_RETURN, &fs) == -1) why = strerror(errno);
    }
    if (why) { munmap((void *)raw, len); close(fd); note("REFUSED %s.nvgx: %s: plain ELF", m->name, why); return -1; }
    m->wfd = fd; m->woff = so; m->wraw = raw; m->wlen = len;
    *elf = raw + so; *elfn = (size_t)sn;
    return 0;
}
static void wrapper_close(struct module *m) {
    if (m->wraw) munmap((void *)m->wraw, m->wlen);
    if (m->wfd >= 0) close(m->wfd);
    m->wraw = NULL; m->wfd = -1;
}
/* the module's final protections: an executable range from the module's file when its bytes are the file's own (no
 * relocation wrote into code), else mprotect */
static int protect_module(struct module *m) {
    unsigned from_file = 0;
    for (unsigned k = 0; k < m->nprot; k++) {
        int prot = (m->prot[k].prot & 1 ? PROT_READ : 0) | (m->prot[k].prot & 2 ? PROT_WRITE : 0) | (m->prot[k].prot & 4 ? PROT_EXEC : 0);
        uint64_t o = m->prot[k].off, n = m->prot[k].size, fo = UINT64_MAX;
        /* a code segment without bss whose file offset and address agree in the page: the tail of its last page shows
         * the file's next bytes, as an ELF loader's own file mapping does */
        if (m->wfd >= 0 && prot == (PROT_READ | PROT_EXEC) && !m->prot[k].written && !(o % 4096) && !(n % 4096))
            for (unsigned i = 0; i < m->nload; i++) {
                uint64_t va = m->load[i].va, end = va + m->load[i].filesz;
                if (o >= va && o < end && o + n <= ((end + 4095) & ~4095ull) && m->load[i].memsz == m->load[i].filesz &&
                    (m->load[i].off - va) % 4096 == 0) fo = m->woff + m->load[i].off + (o - va);
            }
        if (fo != UINT64_MAX && fo + n <= m->wlen) {
            if (mmap(m->base + o, n, PROT_READ | PROT_EXEC, MAP_PRIVATE | MAP_FIXED, m->wfd, (off_t)fo) != MAP_FAILED) { from_file++; continue; }
            if (m->woff) REFUSE("map %s code from its signed wrapper: %s", m->name, strerror(errno));
        }
        if (mprotect(m->base + o, n, prot)) REFUSE("mprotect %s: %s", m->name, strerror(errno));
    }
    if (m->wfd >= 0) note("%s: %u executable ranges from %s", m->name, from_file, m->woff ? "the signed wrapper" : "its file");
    wrapper_close(m);
    return 0;
}
/* A PT_LOAD from the module's file (its signed wrapper, or itself), mapped private where it lands instead of copied:
 * untouched pages stay file-backed (not charged to the process), relocations copy only the pages they write. These are the
 * bytes whose SHA-256 was just checked, the same file object protect_module() already takes the code from. 1: cannot be
 * mapped (the caller copies); -1: refused. prev_end: the first page no earlier segment uses. */
static int map_load(struct module *m, unsigned i, uint64_t prev_end) {
    uint64_t va = m->load[i].va, fs = m->load[i].filesz, off = m->load[i].off;
    uint64_t start = va & ~(uint64_t)(PAGE - 1), end = (va + fs + PAGE - 1) & ~(uint64_t)(PAGE - 1);
    if (m->wfd < 0 || !fs || (off - va) % PAGE || off < va - start || start < prev_end ||
        end > ((m->span + PAGE - 1) & ~(uint64_t)(PAGE - 1))) return 1;
    uint64_t fo = m->woff + off - (va - start);
    if (fo + (va - start) + fs > m->wlen) return 1;
    if (mmap(m->base + start, end - start, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_FIXED, m->wfd, (off_t)fo) == MAP_FAILED)
        REFUSE("%s: map load %u from its file: %s", m->name, i, strerror(errno));
    /* as in the anonymous image: zero outside the file's range (bss tail, the gap before an unaligned start) */
    if (va > start) memset(m->base + start, 0, va - start);
    if (end > va + fs) memset(m->base + va + fs, 0, end - (va + fs));
    return 0;
}
static int map_module(struct module *m) {
    char path[PATH_MAX], sha[65]; unsigned char *raw; size_t len;
#define UNDO() do { if (m->wfd >= 0) wrapper_close(m); else munmap(raw, len); if (m->base) munmap(m->base, m->span); m->base = NULL; } while (0)
    if (snprintf(path, sizeof path, "%s/%s", g_dir, m->name) >= (int)sizeof path) REFUSE("path too long");
    const unsigned char *welf = NULL; size_t welfn = 0;
    if (!wrapper_open(m, &welf, &welfn)) {
        unsigned char d[32]; nvg_sha256(welf, welfn, d);
        for (int i = 0; i < 32; i++) snprintf(sha + 2 * i, 3, "%02x", d[i]);
        if (strcmp(sha, m->sha)) { wrapper_close(m); REFUSE("%s.nvgx: SHA-256 %s, manifest %s", m->name, sha, m->sha); }
        raw = (unsigned char *)welf; len = welfn;   /* read-only; wrapper_close() unmaps it */
    } else {
        if (file_sha256(path, sha, &raw, &len, &m->wfd)) return -1;
        if (m->wfd >= 0) { m->woff = 0; m->wraw = raw; m->wlen = len; }
        if (strcmp(sha, m->sha)) { UNDO(); REFUSE("%s: SHA-256 %s, manifest %s", m->name, sha, m->sha); }
    }
    if (len < 64 || memcmp(raw, "\177ELF\2\1\1", 7)) { UNDO(); REFUSE("%s: not ELF64", m->name); }
    uint64_t phoff; uint16_t phnum; memcpy(&phoff, raw + 32, 8); memcpy(&phnum, raw + 56, 2);
    if (phnum != m->phnum || phoff + phnum * 56ull > len || memcmp(raw + phoff, m->phdr, phnum * 56ull)) { UNDO(); REFUSE("%s: program headers differ", m->name); }
    void *b = mmap(NULL, m->span, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
    if (b == MAP_FAILED) { UNDO(); REFUSE("%s: anon map %llu: %s", m->name, (unsigned long long)m->span, strerror(errno)); }
    m->base = b;
    uint64_t prev_end = 0;
    for (unsigned i = 0; i < m->nload; i++) {
        if (m->load[i].off + m->load[i].filesz > len) { UNDO(); REFUSE("%s: load outside file", m->name); }
        int r = map_load(m, i, prev_end);
        if (r < 0) { UNDO(); return -1; }
        if (r) memcpy(m->base + m->load[i].va, raw + m->load[i].off, m->load[i].filesz);
        uint64_t end = (m->load[i].va + m->load[i].memsz + PAGE - 1) & ~(uint64_t)(PAGE - 1);
        if (end > prev_end) prev_end = end;
    }
    if (m->wfd < 0) munmap(raw, len);   /* else protect_module takes the code from it */
    return 0;
#undef UNDO
}

/* ---------- relocation ---------- */
struct dyninfo { uint64_t rela, relasz, jmprel, pltrelsz, symtab, strtab, strsz; int pltrel; };
static int read_dynamic(struct module *m, struct dyninfo *d) {
    memset(d, 0, sizeof *d);
    for (uint64_t off = m->dyn; off + 16 <= m->span; off += 16) {
        int64_t tag; uint64_t val; memcpy(&tag, m->base + off, 8); memcpy(&val, m->base + off + 8, 8);
        if (tag == 0) break;
        switch (tag) {
        case 7: d->rela = val; break; case 8: d->relasz = val; break;
        case 9: if (val != 24) REFUSE("%s: DT_RELAENT", m->name); break;
        case 23: d->jmprel = val; break; case 2: d->pltrelsz = val; break;
        case 20: d->pltrel = (int)val; break;
        case 6: d->symtab = val; break; case 5: d->strtab = val; break; case 10: d->strsz = val; break;
        case 17: case 18: case 19: case 22: case 35: case 36: case 37: REFUSE("%s: REL/RELR/TEXTREL", m->name);
        default: break;
        }
    }
    if ((d->pltrelsz && d->pltrel != 7) || d->relasz % 24 || d->pltrelsz % 24 || !d->symtab || !d->strtab || !d->strsz ||
        d->rela + d->relasz > m->span || d->jmprel + d->pltrelsz > m->span || d->strtab + d->strsz > m->span) REFUSE("%s: dynamic table", m->name);
    return 0;
}
static const char *symbol_name(struct module *m, const struct dyninfo *d, uint32_t si) {
    if (!si) return "-";
    uint64_t at = d->symtab + (uint64_t)si * 24;
    if (at + 24 > m->span) return NULL;
    uint32_t n; memcpy(&n, m->base + at, 4);
    if (n >= d->strsz) return NULL;
    const char *s = (const char *)m->base + d->strtab + n;
    if (!memchr(s, 0, d->strsz - n)) return NULL;
    return s;
}
static struct reloc *find_rel(struct module *m, uint64_t dst) {
    struct reloc key; key.dst = dst;
    return bsearch(&key, m->rel, m->nrel, sizeof *m->rel, cmp_rel);
}
typedef void *(*slot_fn)(unsigned);
static int resolve_target(char kind, const char *arg, uint64_t a, uint64_t *out) {
    void *p = NULL;
    switch (kind) {
    case 'N': p = dlsym(M.abi, arg); if (!p) REFUSE("ABI export %s missing", arg); break;
    case 'H': p = dlsym(RTLD_DEFAULT, arg); if (!p) REFUSE("host libc %s missing", arg); break;
    case 'S': { slot_fn s = (slot_fn)dlsym(M.abi, "nvg_guest_stdio_slot"); if (!s || a > 2 || !(p = s((unsigned)a))) REFUSE("stdio slot %llu", (unsigned long long)a); break; }
    case 'T': p = dlsym(M.tls, "nvg_tls_get_addr"); if (!p) REFUSE("nvg_tls_get_addr missing"); break;
    default: REFUSE("kind %c not a target", kind);
    }
    *out = (uint64_t)(uintptr_t)p; return 0;
}
static int relocate(struct module *m) {
    struct dyninfo d; if (read_dynamic(m, &d)) return -1;
    uint64_t seen = 0, relative = 0, matched = 0;
    uint64_t tables[2][2] = {{d.rela, d.relasz}, {d.jmprel, d.pltrelsz}};
    for (int t = 0; t < 2; t++) for (uint64_t off = tables[t][0]; off < tables[t][0] + tables[t][1]; off += 24) {
        uint64_t dst, info; int64_t add;
        memcpy(&dst, m->base + off, 8); memcpy(&info, m->base + off + 8, 8); memcpy(&add, m->base + off + 16, 8);
        uint32_t type = (uint32_t)info, si = (uint32_t)(info >> 32);
        if (!type) continue;
        seen++;
        if (dst % 8 || dst + 8 > m->span) REFUSE("%s: relocation target %llx", m->name, (unsigned long long)dst);
        uint64_t value;
        if (type == 8) {
            if (si) REFUSE("%s: RELATIVE with symbol", m->name);
            if (find_rel(m, dst)) REFUSE("%s: RELATIVE target also in manifest", m->name);
            value = (uint64_t)(uintptr_t)m->base + (uint64_t)add; relative++;
        } else {
            struct reloc *r = find_rel(m, dst);
            const char *name = symbol_name(m, &d, si);
            if (!r || !name || r->type != type || r->addend != add || strcmp(r->sym, name))
                REFUSE("%s: relocation %llx type %u sym %s not in manifest", m->name, (unsigned long long)dst, type, name ? name : "?");
            switch (r->kind) {
            case 'I': { struct module *t2 = module_by_id((unsigned)r->a); if (!t2 || r->b >= t2->span) REFUSE("internal target"); value = (uint64_t)(uintptr_t)t2->base + r->b; break; }
            case 'Z': value = 0; break;
            case 'D': case 'O': value = r->a; break;
            default: if (resolve_target(r->kind, r->arg, r->a, &value)) return -1; if (type == 1) value += (uint64_t)add; break;
            }
            matched++;
        }
        memcpy(m->base + dst, &value, 8);
        for (unsigned k = 0; k < m->nprot; k++)
            if ((m->prot[k].prot & 4) && dst + 8 > m->prot[k].off && dst < m->prot[k].off + m->prot[k].size) m->prot[k].written = 1;
    }
    if (seen != m->count || relative != m->relative || matched != m->nrel)
        REFUSE("%s: relocation census %llu/%llu relative %llu/%llu manifest %llu/%zu", m->name, (unsigned long long)seen, (unsigned long long)m->count,
               (unsigned long long)relative, (unsigned long long)m->relative, (unsigned long long)matched, m->nrel);
    return 0;
}

/* The whole manifest of an optional module, its digest checked, when the module is going to be mapped. */
static int optional_read(unsigned k) {
    struct module *m = &OPTM[k];
    if (OS[k].read) return 0;
    free(m->rel); free(m->exp); memset(m, 0, sizeof *m);
    if (parse_manifest(OS[k].manifest, (int)k, 0)) return -1;
    OS[k].read = 1;
    return 0;
}
static int read_ahead(struct module *m) { return optional_read((unsigned)(m - OPTM)) || map_module(m); }

/* A step of the load on every base module at once, each on a thread of its own: in these steps a module writes its own
 * image and struct only. Most of the load is reading some 280 MB of driver in every process that uses it, and so it takes
 * what the largest module takes. The refusal is that of the first module in order, as one by one.
 * ahead: an optional module to read and map meanwhile. Its failure is its own: optional_load() tries again and tells it. */
struct step { int (*fn)(struct module *); struct module *m; pthread_t thread; int on, rc; char error[sizeof g_error]; };
static void *step_run(void *p) {
    struct step *s = p;
    t_error = s->error; s->rc = s->fn(s->m); t_error = NULL;
    return NULL;
}
static int each_module(int (*fn)(struct module *), struct module *ahead) {
    struct step s[MAXMOD + 1]; int rc = 0;
    const unsigned n = M.nmod + (ahead != NULL);
    for (unsigned i = 0; i < n; i++) {
        s[i].fn = i < M.nmod ? fn : read_ahead; s[i].m = i < M.nmod ? &M.mod[i] : ahead; s[i].error[0] = 0;
        s[i].on = i + 1 < n && !pthread_create(&s[i].thread, NULL, step_run, &s[i]);   /* the last one, and any without a thread, here */
    }
    for (unsigned i = 0; i < n; i++) if (!s[i].on) step_run(&s[i]);
    for (unsigned i = 0; i < n; i++) {
        if (s[i].on) pthread_join(s[i].thread, NULL);
        if (s[i].rc && !rc && i < M.nmod) { rc = -1; snprintf(g_error, sizeof g_error, "%s", s[i].error); }
    }
    return rc;
}

/* ---------- optional export interposer (NVG_LINK_INTERPOSE, research only) ----------
 * NVG_LINK_INTERPOSE=/path/hook.dylib names a host library exporting
 *   int nvg_interpose_v1(const char *module, const char *name, uintptr_t real, uintptr_t *replacement);
 * called for every vendor export before it is registered. A non-zero return refuses the load; a replacement
 * registers that host address for the name instead of the vendor's (the vendor image is never written). Unset, the
 * load is exactly as before. Refused as root and inside WindowServer. The hook's path and SHA-256 are part of
 * nvg_inproc_identity, so a run through it is never mistaken for the reviewed path. */
typedef int (*interpose_fn)(const char *, const char *, uintptr_t, uintptr_t *);
static struct { interpose_fn fn; char path[PATH_MAX]; char sha[65]; unsigned replaced; } g_ip;
static int interpose_open(void) {
    const char *p = getenv("NVG_LINK_INTERPOSE");
    if (!p || !*p) return 0;
    if (getuid() == 0 || geteuid() == 0) REFUSE("NVG_LINK_INTERPOSE refused as root");
    const char *prog = getprogname();
    if (prog && !strcmp(prog, "WindowServer")) REFUSE("NVG_LINK_INTERPOSE refused in WindowServer");
    if (p[0] != '/') REFUSE("NVG_LINK_INTERPOSE must be an absolute path");
    unsigned char *raw; size_t len;
    if (file_sha256(p, g_ip.sha, &raw, &len, NULL)) return -1;
    munmap(raw, len);
    void *h = dlopen(p, RTLD_NOW | RTLD_LOCAL);
    if (!h) REFUSE("NVG_LINK_INTERPOSE %s: %s", p, dlerror());
    g_ip.fn = (interpose_fn)dlsym(h, "nvg_interpose_v1");
    if (!g_ip.fn) REFUSE("NVG_LINK_INTERPOSE %s: no nvg_interpose_v1", p);
    snprintf(g_ip.path, sizeof g_ip.path, "%s", p);
    note("interposer %s sha256=%.16s", g_ip.path, g_ip.sha);
    return 0;
}

/* ---------- Stage 146: optional module ---------- */
static double now_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1e3 + t.tv_nsec / 1e6; }
static int optional_fail(unsigned k) {
    snprintf(OS[k].error, sizeof OS[k].error, "%s", g_error); OS[k].state = 3;
    note("optional %s REFUSED %s", OPTM[k].name, OS[k].error);
    return -1;
}
static void optional_trace(void) {
    /* diagnostics only: from the first optional dlopen on, log the guest's link, path, syscall
     * and RM traffic (bounded budgets per facility); results are unchanged */
    if (getenv("NVG_OPTIONAL_TRACE") && !strcmp(getenv("NVG_OPTIONAL_TRACE"), "1")) {
        static const char *const tr[] = { "nvg_link_trace_enable", "nvg_syscall_trace_enable", "nvg_consumer_trace_enable",
            "nvg_fs_trace_enable", "nvg_device_trace_enable", "nvg_path_trace_enable", "nvg_ioctl_trace_enable" };
        for (size_t k = 0; k < sizeof tr / sizeof tr[0]; k++) { void (*f)(void) = dlsym(M.abi, tr[k]); if (f) f(); }
    }
}
struct nvg_nvml_host_v1 { uint32_t abi; void *open, *ioctl, *close, *errno_location; };   /* native/nvml/nvg_nvml.h */
struct nvg_nvml_symbol_v1 { const char *name; void *address; size_t size; };
static int nvml_fail(const char *why) {
    snprintf(NV.error, sizeof NV.error, "%s", why); NV.state = 3;
    note("optional libnvidia-ml.so.1 (xnu-nvg NVML) REFUSED %s", NV.error); return -1;
}
static int nvml_load(void) {
    if (NV.state != 1) return -1;
    NV.triggers++; double t0 = now_ms();
    optional_trace();
    note("optional libnvidia-ml.so.1 requested by the vendor closure: loading xnu-nvg NVML %s sha256=%.16s", NV.path, NV.sha);
    char sha[65];
    if (file_sha256(NV.path, sha, NULL, NULL, NULL) || strcmp(sha, NV.sha)) return nvml_fail("libnvg_nvml.dylib changed since the closure was prepared");
    if (!(NV.dl = dlopen(NV.path, RTLD_NOW | RTLD_LOCAL))) return nvml_fail(dlerror());
    int (*module)(const struct nvg_nvml_host_v1 *, const struct nvg_nvml_symbol_v1 **, unsigned *) = dlsym(NV.dl, "nvg_nvml_module_v1");
    static struct nvg_nvml_host_v1 host;
    host = (struct nvg_nvml_host_v1){ 1u, dlsym(M.abi, "nvg_guest_open"), dlsym(M.abi, "nvg_guest_ioctl_abi"), dlsym(M.abi, "nvg_guest_close"), dlsym(M.abi, "nvg_errno_location") };
    int (*exps)(unsigned, const char *, const char *, uintptr_t, size_t) = dlsym(M.abi, "nvg_link_export_sized");
    int (*publish)(unsigned) = dlsym(M.abi, "nvg_link_publish_native");
    if (!module || !host.open || !host.ioctl || !host.close || !host.errno_location || !exps || !publish) return nvml_fail("NVML module or ABI runtime entry points missing (rebuild)");
    const struct nvg_nvml_symbol_v1 *sym = NULL; unsigned n = 0;
    int rc = module(&host, &sym, &n);
    if (rc || !sym || !n) { char e[64]; snprintf(e, sizeof e, "nvg_nvml_module_v1 rc=%d", rc); return nvml_fail(e); }
    for (unsigned j = 0; j < n; j++)
        if (!sym[j].name || !sym[j].address || exps(NVML_ID, sym[j].name, "", (uintptr_t)sym[j].address, sym[j].size)) return nvml_fail("NVML export refused by the link bridge");
    if (publish(NVML_ID)) return nvml_fail("native publish refused");
    NV.load_ms = now_ms() - t0; NV.state = 2;
    note("optional libnvidia-ml.so.1 (xnu-nvg NVML, %u exports) loaded in %.1f ms", n, NV.load_ms);
    return 0;
}
/* Runs on the guest thread that first dlopen()s the module, under the link bridge's load lock. */
static int optional_load(unsigned id) {
    if (id == NVML_ID) return nvml_load();
    unsigned k = 0; while (k < NOPT && OSPEC[k].id != id) k++;
    if (k == NOPT || OS[k].state != 1) return -1;
    OS[k].triggers++;
    double t0 = now_ms();
    optional_trace();
    struct module *m = &OPTM[k];
    const char *offline = getenv("NVG_OFFLINE_COMPILE");   /* compile only: no RM was started, so no CUDA driver */
    if (offline && !strcmp(offline, "1") && !strcmp(m->soname, "libcuda.so.1")) {
        set_error("no GPU: NVG_OFFLINE_COMPILE=1 only loads NVIDIA's compilers, libcuda.so.1 is not offered");
        return optional_fail(k);
    }
    note("optional %s requested by the vendor closure: mapping", m->soname);
    if (optional_read(k)) return optional_fail(k);
    for (unsigned j = 0; j < m->ndep; j++) {   /* its DT_NEEDED optional modules first, the exact files the manifest was built against */
        unsigned kd = 0; while (kd < NOPT && OSPEC[kd].id != m->dep[j]) kd++;
        if (kd < NOPT && OS[kd].state == 1 && optional_load(m->dep[j])) { set_error("needed module %s: %s", OPTM[kd].name, OS[kd].error); return optional_fail(k); }
        if (kd == NOPT || OS[kd].state != 2 || strcmp(OPTM[kd].sha, m->depsha[j])) { set_error("needed module %u is not loaded or is not the file of the manifest", m->dep[j]); return optional_fail(k); }
    }
    if (OSPEC[k].id == 32u) {
        /* SANDBOX_RUNTIME=1, guest-only (cuda-analisis/sandbox-runtime.md): libcuda's cuInit then tolerates that its
         * cross-process UVM fd server (abstract AF_UNIX SOCK_SEQPACKET "cuda-uvmfd-<ns>-<pid>") cannot be mounted,
         * which Darwin's AF_UNIX cannot do. Lost: another process fetching this process's UVM fd (debugger tools).
         * In-process CUDA, IPC, MPS, ptrace and every validation are unchanged. A host value always wins; the host
         * environ is never written. */
        /* Over NVGRM (XnuNvgRM registered, the K1 boot) the default is not to set it (Isaac, 2026-12-04, after the
         * regression in 2508c38b:docs/historico/diseno/K-UVM-nvgrm.md §13: k1cu2/k1rt1 with it, k1sbx1/k1sbx2/k1sbx3 without, identical).
         * There nvidia-uvm has no mmu_notifier, answers UVM_MM_INITIALIZE with NV_WARN_NOTHING_TO_DO ("the MM FD is not
         * required"), and libcuda mounts no cuda-uvmfd server either way, so SANDBOX_RUNTIME changes nothing. Over the
         * reference driver's NVRM and NVGUVM (the stick) it stays =1: no run without it there. NVG_SANDBOX_RUNTIME_DEFAULT=1 or =0
         * overrides the choice; a host value always wins. */
        const char *dflt = getenv("NVG_SANDBOX_RUNTIME_DEFAULT"), *host = getenv("SANDBOX_RUNTIME");
        int (*xnvg)(void) = dlsym(M.abi, "rmt_xnvg_present");
        int set = dflt && !strcmp(dflt, "0") ? 0 : dflt && !strcmp(dflt, "1") ? 1 : !(xnvg && xnvg());
        if (host) note("guest SANDBOX_RUNTIME kept from the host environment");
        else if (!set) note("guest SANDBOX_RUNTIME not set (%s): libcuda's own choice of a cuda-uvmfd server",
                            dflt ? "NVG_SANDBOX_RUNTIME_DEFAULT=0" : "NVGRM default");
        else {
            int (*envdef)(const char *, const char *) = dlsym(M.abi, "nvg_guest_env_default");
            int er = envdef ? envdef("SANDBOX_RUNTIME", "1") : -1;
            note("guest SANDBOX_RUNTIME %s", er == 0 || er == 17 ? "=1 for the CUDA guest only (no cuda-uvmfd server)" : "default refused");
        }
    }
    if (OSPEC[k].id == 32u) {
        /* Reposo (Isaac, 27-dic): CUDA_DISABLE_PERF_BOOST=1 is NVIDIA's own libcuda switch (driver 580 on). libcuda then
         * holds no BOOST_TO_MAX while a context lives, so an idle CUDA process lets the card drop its clocks; under load
         * the RM raises them as usual. A host value wins: CUDA_DISABLE_PERF_BOOST=0 is NVIDIA's default, boost held. */
        int (*envdef)(const char *, const char *) = dlsym(M.abi, "nvg_guest_env_default");
        int er = envdef ? envdef("CUDA_DISABLE_PERF_BOOST", "1") : -1;
        note("guest CUDA_DISABLE_PERF_BOOST %s", getenv("CUDA_DISABLE_PERF_BOOST") ? "kept from the host environment" : er == 0 || er == 17 ? "=1: no CUDA boost held at idle" : "default refused");
    }
    if (OSPEC[k].id == 93u) {
        /* NVIDIA's ICD loader looks for drivers in /etc/OpenCL/vendors, which macOS does not have: its own variable
         * names NVIDIA's ICD (what nvidia.icd holds on Linux). A host value wins. */
        int (*envdef)(const char *, const char *) = dlsym(M.abi, "nvg_guest_env_default");
        int er = envdef ? envdef("OCL_ICD_FILENAMES", "libnvidia-opencl.so.1") : -1;
        note("guest OCL_ICD_FILENAMES %s", er == 0 || er == 17 ? "=libnvidia-opencl.so.1" : "default refused");
    }
    if (OSPEC[k].id == 35u) {
        /* __NGX_DISABLE_UPDATER=1, guest-only: NGX core would otherwise fork/execvp nvidia-ngx-updater (an OTA download
         * of model snippets), which this driver does not ship. Snippets come only from the pinned files in the driver root. */
        int (*envdef)(const char *, const char *) = dlsym(M.abi, "nvg_guest_env_default");
        int er = envdef ? envdef("__NGX_DISABLE_UPDATER", "1") : -1;
        note("guest __NGX_DISABLE_UPDATER %s", getenv("__NGX_DISABLE_UPDATER") ? "kept from the host environment" : er == 0 || er == 17 ? "=1 for the NGX guest only" : "default refused");
    }
    if ((!m->base && map_module(m)) || relocate(m)) return optional_fail(k);
    for (size_t i = 0; i < m->nrel; i++) if (!strcmp(m->rel[i].sym, "__stack_chk_fail")) {
        /* built with the stack protector: its guard reads (%fs:0x28) fault on Darwin and are served by native/fs_guard.c */
        int (*guard)(uintptr_t, size_t) = dlsym(M.abi, "nvg_fsguard_register");
        if (!guard) { set_error("%s needs the stack-protector guard (rebuild libnvg_abi)", m->name); return optional_fail(k); }
        if (guard((uintptr_t)m->base, (size_t)m->span)) { set_error("stack-protector guard register %s", m->name); return optional_fail(k); }
        note("stack-protector guard served for %s", m->name);
        break;
    }
    if (m->tls_memsz) {   /* dynamic TLS only (checked by the manifest builder): a late template, blocks made on first use */
        int (*late)(unsigned, const void *, size_t, size_t, size_t) = dlsym(M.tls, "nvg_tls_register_late");
        if (!late) { set_error("TLS runtime without late templates (rebuild libnvg_tls)"); return optional_fail(k); }
        if (late(m->id, m->base + m->tls_va, m->tls_filesz, m->tls_memsz, m->tls_align)) { set_error("late TLS register %s", m->name); return optional_fail(k); }
    }
    int (*image)(unsigned, uintptr_t, size_t, const void *, unsigned) = dlsym(M.abi, "nvg_link_image");
    int (*dyn)(unsigned, uintptr_t) = dlsym(M.abi, "nvg_link_dynamic");
    int (*exps)(unsigned, const char *, const char *, uintptr_t, size_t) = dlsym(M.abi, "nvg_link_export_sized");
    int (*rec)(unsigned, const char *, uintptr_t, uintptr_t) = dlsym(M.abi, "nvg_link_symbol_record");
    int (*publish)(unsigned) = dlsym(M.abi, "nvg_link_publish");
    if (!image || !dyn || !exps || !rec || !publish) { set_error("link bridge late exports missing"); return optional_fail(k); }
    uintptr_t b = (uintptr_t)m->base;
    if (image(m->id, b, m->span, m->phdr, (unsigned)m->phnum)) { set_error("late link image"); return optional_fail(k); }
    if (dyn(m->id, b + m->dyn)) { set_error("late link dynamic"); return optional_fail(k); }
    for (size_t j = 0; j < m->nexp; j++) {
        struct expo *e = &m->exp[j];
        if (exps(m->id, e->name, "", b + e->value, e->size) || rec(m->id, e->name, b + e->value, b + e->record)) { set_error("late link export %s", e->name); return optional_fail(k); }
    }
    /* Its runtime dlvsym names become visible with the module, under its id, never before it is published:
     * the base closure's namespace is unchanged until the vendor closure dlopen()s the optional module. */
    for (unsigned j = 0; j < m->nvexp; j++) {
        uint64_t addr;
        if (resolve_target(m->vexp[j].kind, m->vexp[j].target, 0, &addr)) return optional_fail(k);
        if (exps(m->id, m->vexp[j].name, m->vexp[j].version, (uintptr_t)addr, 0)) { set_error("late link versioned export %s", m->vexp[j].name); return optional_fail(k); }
    }
    if (protect_module(m)) return optional_fail(k);
    if (OSPEC[k].id == 35u) {
        /* The NGX core finds the driver's builtin snippets (libnvidia-ngx-builtin-dlssd, Ray Reconstruction) in its
         * own directory, taken from dladdr's dli_fname (2508c38b:docs/historico/diseno/ngx-analisis.md 2.6, step 4). glibc reports the path
         * the object was loaded from: publish the real, hashed file's path. Only for the core: other modules keep
         * their bare names, which is what their dlopen()s of siblings are validated against. */
        int (*lpath)(unsigned, const char *) = dlsym(M.abi, "nvg_link_late_path");
        char dir[PATH_MAX], full[PATH_MAX];
        if (!lpath || !realpath(g_dir, dir) || snprintf(full, sizeof full, "%s/%s", dir, m->name) >= (int)sizeof full || lpath(m->id, full)) {
            set_error("late link path %s", m->name); return optional_fail(k);
        }
        note("optional %s dladdr path %s", m->name, full);
        /* LaunchNGXUpdater forks only to exec nvidia-ngx-updater: its fork call site (by the module's verified
         * SHA-256) gets a real child from fork_exec_bridge.c instead of the refusal that leaked its pipe. */
        int (*fx)(const char *, uintptr_t, size_t) = dlsym(M.abi, "nvg_fork_exec_module");
        if (!fx) { set_error("ABI runtime without the fork-for-exec bridge (rebuild libnvg_abi)"); return optional_fail(k); }
        int armed = fx(m->sha, (uintptr_t)m->base, (size_t)m->span);
        note("optional %s fork-for-exec sites armed=%d", m->name, armed);
    }
    if (publish(m->id)) { set_error("late link publish"); return optional_fail(k); }
    /* The host unwinder must see the module's frames before any of its code runs: rtcore throws and catches
     * through the libgcc_s bridge (unwind_bridge.c). No PT_GNU_EH_FRAME is accepted; a malformed one refuses. */
    int (*unw)(uintptr_t, size_t, const void *, unsigned) = dlsym(M.abi, "nvg_unwind_register_image");
    if (!unw) { set_error("ABI runtime without the unwinder bridge (rebuild libnvg_abi)"); return optional_fail(k); }
    int uw = unw(b, m->span, m->phdr, (unsigned)m->phnum);
    if (uw < 0) { set_error("eh_frame registration %s", m->name); return optional_fail(k); }
    note("%s eh_frame %s", m->name, uw ? "absent" : "registered with the host unwinder");
    note("mapped %s base=%p span=0x%llx sha256=%.16s relocations=%llu (optional)", m->name, (void *)m->base, (unsigned long long)m->span, m->sha, (unsigned long long)m->count);
    if (m->init) {
        char *argv[2] = { "xnu-nvg-first-exec", NULL }; char *envp[1] = { NULL };
        void (*init)(int, char **, char **) = (void (*)(int, char **, char **))(uintptr_t)(m->base + m->init);
        init(1, argv, envp);
        note("init %s returned", m->name);
    }
    for (uint64_t j = 0; j < m->init_count; j++) {   /* after DT_INIT, in array order, as glibc's call_init */
        char *argv[2] = { "xnu-nvg-first-exec", NULL }; char *envp[1] = { NULL };
        uint64_t fn; memcpy(&fn, m->base + m->init_array + 8 * j, 8);
        int code = 0;
        for (unsigned l = 0; l < m->nload; l++)
            if ((m->load[l].flags & 1) && fn >= (uint64_t)(uintptr_t)m->base + m->load[l].va && fn < (uint64_t)(uintptr_t)m->base + m->load[l].va + m->load[l].memsz) code = 1;
        if (!code) { set_error("%s init_array[%llu] outside its code", m->name, (unsigned long long)j); return optional_fail(k); }
        ((void (*)(int, char **, char **))(uintptr_t)fn)(1, argv, envp);
    }
    if (m->init_count) note("init_array %s: %llu constructors returned", m->name, (unsigned long long)m->init_count);
    OS[k].load_ms = now_ms() - t0; OS[k].state = 2;
    note("optional %s loaded in %.1f ms", m->name, OS[k].load_ms);
    return 0;
}
/* Stage 149: NGX's signed-snippet copy. NGX core (nvLoadSignedLibraryW) verifies a snippet's ".nvsig" signature, copies
 * the file into an unlinked mkstemp file, zeroes the 0x180 signature bytes after the section's 8-byte header in that copy
 * (fwrite at nvsig+8, libnvidia-ngx.so.620.70.06 VA 0xc4f2c) and dlopen()s "/proc/self/fd/N". The section is not
 * allocated and lies outside every PT_LOAD, so the mapped image is the same either way. Returns the zeroed range
 * [lo,hi) of a pinned image, or -1 when the image has no such section or it overlaps anything that is loaded. */
static int nvsig_range(const unsigned char *raw, size_t len, uint64_t *lo, uint64_t *hi) {
    if (len < 64 || memcmp(raw, "\177ELF\2\1\1", 7)) return -1;
    uint64_t phoff, shoff; uint16_t phnum, shentsize, shnum, shstrndx;
    memcpy(&phoff, raw + 0x20, 8); memcpy(&shoff, raw + 0x28, 8); memcpy(&phnum, raw + 0x38, 2);
    memcpy(&shentsize, raw + 0x3a, 2); memcpy(&shnum, raw + 0x3c, 2); memcpy(&shstrndx, raw + 0x3e, 2);
    if (shentsize != 64 || !shnum || shstrndx >= shnum || shoff > len || (uint64_t)shnum * 64 > len - shoff) return -1;
    if (phoff > len || (uint64_t)phnum * 56 > len - phoff) return -1;
    const unsigned char *str = raw + shoff + 64ull * shstrndx; uint64_t stroff, strsz;
    memcpy(&stroff, str + 24, 8); memcpy(&strsz, str + 32, 8);
    if (stroff > len || strsz > len - stroff) return -1;
    int found = 0; uint64_t off = 0, size = 0;
    for (unsigned i = 0; i < shnum; i++) {
        const unsigned char *sh = raw + shoff + 64ull * i; uint32_t name, type; uint64_t flags, o, z;
        memcpy(&name, sh, 4); memcpy(&type, sh + 4, 4); memcpy(&flags, sh + 8, 8); memcpy(&o, sh + 24, 8); memcpy(&z, sh + 32, 8);
        if (name >= strsz || strsz - name < 7 || memcmp(raw + stroff + name, ".nvsig", 7)) continue;
        if (found || type != 1 || (flags & 2) || z <= 8 || o > len || z > len - o) return -1;   /* one PROGBITS, not SHF_ALLOC */
        found = 1; off = o; size = z;
    }
    if (!found || off < phoff + 56ull * phnum || (off < shoff + 64ull * shnum && off + size > shoff)) return -1;
    for (unsigned i = 0; i < phnum; i++) {
        const unsigned char *ph = raw + phoff + 56ull * i; uint32_t type; uint64_t o, fz;
        memcpy(&type, ph, 4); memcpy(&o, ph + 8, 8); memcpy(&fz, ph + 32, 8);
        if (type == 1 && off < o + fz && o < off + size) return -1;
    }
    *lo = off + 8; *hi = off + size; return 0;
}
/* Stage 149: the link bridge's dlopen("/proc/self/fd/N") resolver. The guest descriptor's whole content must be, byte
 * for byte, the pinned file (its SHA-256 re-checked here) of a deferred optional module of this closure, either as it
 * is or as NGX's signed-snippet copy (nvsig_range: only the non-loaded signature bytes zeroed). The module is then
 * loaded from its manifest exactly as dlopen(<its name>) would, so the loaded image is the one NGX verified. No other
 * image is accepted and nothing is mapped from the descriptor itself. */
static int optional_fd_resolve(int gfd, char *name, size_t cap) {
    int (*pin)(int) = dlsym(M.abi, "nvg_guest_pin_native");
    if (!pin) return 38;
    int fd = pin(gfd);
    if (fd < 0) { note("REFUSED dlopen /proc/self/fd/%d: not a host-backed guest descriptor", gfd); return 9; }
    struct stat st; char sha[65] = ""; int rc = 2; const char *hit = NULL, *how = "";
    unsigned char *img = MAP_FAILED; size_t n = 0;
    if (!fstat(fd, &st) && S_ISREG(st.st_mode) && st.st_size > 0 && st.st_size <= (2048ll << 20)) {
        n = (size_t)st.st_size; img = mmap(NULL, n, PROT_READ, MAP_PRIVATE, fd, 0);
    }
    close(fd);
    if (img != MAP_FAILED) {
        unsigned char d[32]; nvg_sha256(img, n, d);
        for (int i = 0; i < 32; i++) snprintf(sha + 2 * i, 3, "%02x", d[i]);
        char saved[sizeof g_error]; memcpy(saved, g_error, sizeof saved);
        for (unsigned k = 0; !hit && k < NOPT; k++) {
            if (OS[k].state != 1 && OS[k].state != 2) continue;
            char path[PATH_MAX], psha[65]; unsigned char *raw; size_t len; struct stat ps;
            if (snprintf(path, sizeof path, "%s/%s", g_dir, OPTM[k].name) >= (int)sizeof path || stat(path, &ps) || (size_t)ps.st_size != n) continue;
            if (file_sha256(path, psha, &raw, &len, NULL)) continue;
            if (len == n && !strcmp(psha, OPTM[k].sha)) {
                uint64_t lo, hi;
                if (!memcmp(img, raw, n)) { hit = OPTM[k].name; how = "identical to the pinned file"; }
                else if (!nvsig_range(raw, len, &lo, &hi) && !memcmp(img, raw, lo) && !memcmp(img + hi, raw + hi, n - hi)) {
                    uint64_t z = lo; while (z < hi && !img[z]) z++;
                    if (z == hi) { hit = OPTM[k].name; how = "pinned file with its .nvsig signature zeroed (outside every PT_LOAD)"; }
                }
            }
            munmap(raw, len);
        }
        memcpy(g_error, saved, sizeof saved);
        munmap(img, n);
    }
    if (hit && snprintf(name, cap, "%s", hit) < (int)cap) rc = 0;
    note("dlopen /proc/self/fd/%d: %zu bytes sha256=%.16s -> %s%s%s%s", gfd, n, sha[0] ? sha : "-", rc ? "refused (not the image of an optional module of this closure)" : hit, rc ? "" : " (", how, rc ? "" : ")");
    return rc;
}
/* At every start, the head of each optional manifest: its module's name and the base it was made for. There are over fifty,
 * some 3.6 MB of text, and a program uses a few: optional_read() does the rest of one when it is asked for. */
static void optional_heads(void) {
    const char *e = getenv("NVG_OPTIONAL_CUDA");
    const char *prog = getprogname();
    int off = e && !strcmp(e, "0"), ws = prog && !strcmp(prog, "WindowServer");
    if (off || ws) {
        for (unsigned k = 0; k < NOPT; k++) OS[k].state = 4;
        NV.state = 4;
        note("optional modules disabled %s", off ? "(NVG_OPTIONAL_CUDA=0)" : "in WindowServer"); return;
    }
    for (unsigned k = 0; k < NOPT; k++) {
        if (access(OS[k].manifest, R_OK)) { OS[k].state = 0; continue; }
        /* NVIDIA's NVML serves by default (ox35-ox37: device, memory, temperature, power and NGX on the RTX 5050);
         * NVG_NVML=own keeps xnu-nvg's NVML instead */
        if (OSPEC[k].id == 48u && getenv("NVG_NVML") && !strcmp(getenv("NVG_NVML"), "own")) { OS[k].state = 4; note("NVIDIA's libnvidia-ml.so.1 not offered (NVG_NVML=own); xnu-nvg's NVML serves"); continue; }
        t_error = OS[k].error;
        OS[k].state = parse_manifest(OS[k].manifest, (int)k, 1) ? 3 : 1;
        t_error = NULL;
        if (OS[k].state == 3) note("optional manifest refused: %s", OS[k].error);
    }
}
/* the library the program is going to open as soon as the base is up (libcuda, NVRTC...), when it is one of them */
static struct module *wanted(void) {
    const char *soname = g_want;
    for (unsigned k = 0; soname && k < NOPT; k++) if (OS[k].state == 1 && !strcmp(OPTM[k].soname, soname)) return &OPTM[k];
    return NULL;
}
/* Before the freeze: reserve their sonames. A missing, disabled or refused manifest leaves the base closure exactly as it
 * was: the vendor's dlopen of the name then fails as before. */
static void optional_prepare(void) {
    if (NV.state == 4) return;   /* disabled */
    int (*defer)(unsigned, const char *, const char *, int (*)(unsigned)) = dlsym(M.abi, "nvg_link_defer");
    int (*fdres)(int (*)(int, char *, size_t)) = dlsym(M.abi, "nvg_link_fd_resolver");
    if (!fdres || fdres(optional_fd_resolve)) note("FAILED dlopen(/proc/self/fd/N) resolver not installed");
    for (unsigned k = 0; k < NOPT; k++) {
        if (OS[k].state != 1) continue;
        if (!defer || defer(OPTM[k].id, OPTM[k].name, OPTM[k].soname, optional_load)) { snprintf(OS[k].error, sizeof OS[k].error, "link defer refused"); OS[k].state = 3; continue; }
        note("optional %s (%s) deferred until the vendor closure dlopen()s it", OPTM[k].soname, OPTM[k].name);
    }
    for (unsigned k = 0; k < NOPT; k++) if (OSPEC[k].id == 48u && OS[k].state == 1) {   /* the vendor's NVML answers for libnvidia-ml.so.1 */
        NV.state = 4; note("xnu-nvg NVML not offered: NVIDIA's %s serves libnvidia-ml.so.1", OPTM[k].name); return;
    }
    if (access(NV.path, R_OK)) { NV.state = 0; return; }
    t_error = NV.error;
    int hashed = file_sha256(NV.path, NV.sha, NULL, NULL, NULL);
    t_error = NULL;
    if (hashed) { NV.state = 3; return; }
    if (!defer || defer(NVML_ID, "libnvg-nvml.so.1", "libnvidia-ml.so.1", optional_load)) { snprintf(NV.error, sizeof NV.error, "link defer refused"); NV.state = 3; return; }
    NV.state = 1;
    note("optional libnvidia-ml.so.1 (xnu-nvg NVML %s) deferred until the vendor closure dlopen()s it, sha256=%.16s", NV.path, NV.sha);
}

/* ---------- link registry (link_support.verify_registry + register_abi_providers) ---------- */
struct nvg_phdr_in { uint32_t type, flags; uint64_t offset, vaddr, paddr, filesz, memsz, align; };
static int link_registry(void) {
    int (*reg)(unsigned, const char *, const char *) = dlsym(M.abi, "nvg_link_register");
    int (*exps)(unsigned, const char *, const char *, uintptr_t, size_t) = dlsym(M.abi, "nvg_link_export_sized");
    int (*exp)(unsigned, const char *, const char *, uintptr_t) = dlsym(M.abi, "nvg_link_export");
    int (*image)(unsigned, uintptr_t, size_t, const void *, unsigned) = dlsym(M.abi, "nvg_link_image");
    int (*dyn)(unsigned, uintptr_t) = dlsym(M.abi, "nvg_link_dynamic");
    int (*rec)(unsigned, const char *, uintptr_t, uintptr_t) = dlsym(M.abi, "nvg_link_symbol_record");
    int (*worker)(void) = dlsym(M.abi, "nvg_link_enable_worker_scope");
    int (*freeze)(void) = dlsym(M.abi, "nvg_link_freeze");
    if (!reg || !exps || !exp || !image || !dyn || !rec || !worker || !freeze) REFUSE("link bridge exports missing");
    if (getenv("NVG_LINK_TRACE") && !strcmp(getenv("NVG_LINK_TRACE"), "1")) {   /* diagnostics: the guest's dlopen/dlsym, 256 lines */
        void (*trace)(void) = dlsym(M.abi, "nvg_link_trace_enable");
        if (trace) trace();
    }
    for (unsigned i = 0; i < M.nmod; i++) {
        struct module *m = &M.mod[i]; uintptr_t b = (uintptr_t)m->base;
        if (reg(m->id, m->name, m->soname)) REFUSE("link register %s", m->name);
        if (image(m->id, b, m->span, m->phdr, (unsigned)m->phnum)) REFUSE("link image %s", m->name);
        if (dyn(m->id, b + m->dyn)) REFUSE("link dynamic %s", m->name);
        /* a research run names where each vendor image lies, so a fault in one can be placed without symbols */
        if (g_ip.fn) { fprintf(stderr, "NVG_INTERPOSE_MODULE %s base=%p span=0x%llx\n", m->name, (void *)m->base, (unsigned long long)m->span); fflush(stderr); }
        for (size_t k = 0; k < m->nexp; k++) {
            struct expo *e = &m->exp[k];
            uintptr_t addr = b + e->value;
            if (g_ip.fn) {
                uintptr_t r = 0;
                if (g_ip.fn(m->name, e->name, addr, &r)) REFUSE("interposer refused %s %s", m->name, e->name);
                if (r) { note("interposed %s %s", m->name, e->name); addr = r; g_ip.replaced++; }
            }
            if (exps(m->id, e->name, "", addr, e->size)) REFUSE("link export %s", e->name);
            if (rec(m->id, e->name, addr, b + e->record)) REFUSE("link record %s", e->name);
        }
    }
    for (unsigned i = 0; i < M.nprov; i++) {
        struct provider *p = &M.prov[i];
        if (reg(p->slot, p->name, p->name)) REFUSE("provider register %s", p->name);
        for (size_t k = 0; k < p->n; k++) {
            uint64_t addr;
            if (resolve_target(p->e[k].kind, p->e[k].target, (uint64_t)strtoull(p->e[k].target, NULL, 10), &addr)) return -1;
            if (exp(p->slot, p->e[k].name, p->e[k].version, (uintptr_t)addr)) REFUSE("provider export %s %s", p->e[k].name, p->e[k].version);
        }
    }
    optional_prepare();
    if (worker()) REFUSE("worker scope refused");
    if (freeze()) REFUSE("namespace freeze refused");
    return 0;
}

/* ---------- RM preflight (worker_rm.start) ---------- */
struct rm_version { uint32_t cmd, reply; char version[64]; };
struct rm_card { uint8_t valid, pad0[3]; uint32_t domain; uint8_t bus, slot, function, pad1; uint16_t vendor, device; uint32_t gpu_id;
                 uint16_t irq, pad2; uint64_t reg_address, reg_size, fb_address, fb_size; uint32_t minor; uint8_t name[10], pad3[2]; };
_Static_assert(sizeof(struct rm_card) == 72 && sizeof(struct rm_version) == 72, "RM preflight ABI");
static struct rm_card g_card; static char g_rm_version[64];
static int rm_start(void) {
    int (*independent)(void) = dlsym(M.abi, "nvg_nvrm_independent_transport_v1");
    if (!independent || independent() != 1) REFUSE("independent NVGRM transport required; replace legacy libnvg_abi");
    int (*start)(void) = dlsym(M.abi, "nvg_nvrm_start_worker_roots");
    int (*op)(const char *, int) = dlsym(M.abi, "nvg_guest_open_control");
    int (*cl)(int) = dlsym(M.abi, "nvg_guest_close");
    int (*ver)(int, struct rm_version *) = dlsym(M.abi, "nvg_guest_version");
    int (*card)(int, struct rm_card *, size_t) = dlsym(M.abi, "nvg_guest_card");
    int (*caps)(int, uint64_t *) = dlsym(M.abi, "nvg_guest_caps");
    int (*index)(int, uint32_t *) = dlsym(M.abi, "nvg_guest_nvrm_index");
    int (*ns)(const struct rm_card *) = dlsym(M.abi, "nvg_worker_device_namespace_enable");
    int *(*eloc)(void) = dlsym(M.abi, "nvg_errno_location");
    int (*service_count)(void) = dlsym(M.abi, "nvg_nvrm_transport_service_count_v1");
    if (!start || !op || !cl || !ver || !card || !caps || !index || !ns || !eloc || !service_count)
        REFUSE("RM bridge exports missing (rebuild independent NVGRM runtime)");
    int services = service_count();
    if (services != 1) {
        if (services == 0)
            REFUSE("XnuNvgRM service absent: independent K1 kernel is not active; boot the dedicated K1 OpenCore entry before real ICD validation");
        if (services < 0)
            REFUSE("IOKit query for XnuNvgRM failed");
        REFUSE("ambiguous XnuNvgRM services: found %d, expected exactly one", services);
    }
    int rc = start();
    if (rc) REFUSE("RM backend start refused: %d (service_count=%d; check K1 RMT user client and non-root execution)", rc, services);
    const char *(*adapter)(void) = dlsym(M.abi, "nvg_nvrm_adapter_name");
    if (!adapter || !adapter() || strcmp(adapter(), "xnvg-v1")) REFUSE("unexpected RM transport");
    int ctl = op("/dev/nvidiactl", 0x80002);
    if (ctl < 3) REFUSE("RM open nvidiactl: %d", *eloc());
    struct rm_version v = { .cmd = 50 }; uint64_t c = 0; uint32_t idx = 0; int dev = -1;
    if (ver(ctl, &v) || v.reply != 1 || strncmp(v.version, M.driver, sizeof v.version)) { cl(ctl); REFUSE("RM version %.64s, manifest %s", v.version, M.driver); }
    if (card(ctl, &g_card, 1) || caps(ctl, &c) || g_card.valid != 1 || g_card.vendor != 0x10de || !g_card.device || g_card.minor) { cl(ctl); REFUSE("RM card refused"); }
    dev = op("/dev/nvidia0", 0x80002);
    if (dev < 3 || index(dev, &idx)) { if (dev >= 3) cl(dev); cl(ctl); REFUSE("RM device index refused"); }
    if (cl(dev) || cl(ctl)) REFUSE("RM preflight close");
    if ((rc = ns(&g_card))) REFUSE("virtual device namespace refused: %d", rc);
    snprintf(g_rm_version, sizeof g_rm_version, "%.63s", v.version);
    note("rm version=%s pci=%04x:%04x gpu_id=0x%x caps=0x%llx index=%u", g_rm_version, g_card.vendor, g_card.device, g_card.gpu_id, (unsigned long long)c, idx);
    return 0;
}

/* ---------- stdio ---------- */
/* The guest's stdin/stdout/stderr. Temporary files first; a sandbox that forbids creating files (Chromium's GPU
 * helper, DockHelper) gets anonymous pipes, which nvg_guest_stdio_init accepts too and which touch no path: stdin is a
 * pipe at end of file, stdout and stderr share one pipe whose read end stays open in this process (no SIGPIPE) and whose
 * write end is non-blocking (a guest that fills it gets EAGAIN on its write, never a hang). */
static int g_stdio_sink[2] = { -1, -1 };
static int stdio_pipe_eof(void) {
    int p[2]; if (pipe(p)) return -1;
    close(p[1]); fcntl(p[0], F_SETFD, FD_CLOEXEC); return p[0];
}
static int stdio_pipe_sink(void) {
    if (g_stdio_sink[1] < 0) {
        int p[2]; if (pipe(p)) return -1;
        fcntl(p[0], F_SETFD, FD_CLOEXEC); fcntl(p[1], F_SETFD, FD_CLOEXEC);
        fcntl(p[1], F_SETFL, fcntl(p[1], F_GETFL) | O_NONBLOCK);
        g_stdio_sink[0] = p[0]; g_stdio_sink[1] = p[1];
    }
    return dup(g_stdio_sink[1]);
}
static int stdio_temp_fd(int input) {
    FILE *f = tmpfile(); int fd = -1;
    if (f) { fd = dup(fileno(f)); fclose(f); }
    if (fd < 0) fd = input ? stdio_pipe_eof() : stdio_pipe_sink();
    return fd;
}
static int stdio_start(void) {
    int (*init)(int, int, int) = dlsym(M.abi, "nvg_guest_stdio_init");
    if (!init) REFUSE("stdio bridge missing");
    int in = stdio_temp_fd(1), out = stdio_temp_fd(0);
    if (in < 0 || out < 0) { int e = errno; if (in >= 0) close(in); if (out >= 0) close(out); REFUSE("stdio: no temporary file and no pipe (errno %d)", e); }
    struct stat st; int err = -1;
    if (!fstat(2, &st) && (S_ISREG(st.st_mode) || S_ISFIFO(st.st_mode))) err = dup(2);
    if (err < 0) err = stdio_temp_fd(0);
    if (err < 0) { close(in); close(out); REFUSE("stderr: no temporary file and no pipe"); }
    int rc = init(in, out, err);
    close(err); close(in); close(out);   /* the bridge duplicated its sources */
    if (rc) REFUSE("guest stdio refused");
    return 0;
}

/* ---------- entry ---------- */
static void (*g_gipa)(void);
static int32_t (*g_negotiate)(uint32_t *);
static uint32_t g_icd_version;
static int g_state;   /* 0 never, 1 ready, -1 refused */
static pthread_once_t g_once = PTHREAD_ONCE_INIT;

#ifndef NVG_DEFAULT_DRIVER_VERSION
#error "NVG_DEFAULT_DRIVER_VERSION must be provided by native/build_inproc.sh"
#endif

static int locate(void) {
    Dl_info info; const char *e;
    char here[PATH_MAX] = ".";
    const char *selected = getenv("NVG_DRIVER_VERSION");
    if (!selected || !*selected) selected = NVG_DEFAULT_DRIVER_VERSION;
    /* This dylib, its base manifest and its vendor directory are one build unit. Never silently
     * combine code built against .85.02 with a .70.06 closure (or the reverse). */
    if (strcmp(selected, NVG_DEFAULT_DRIVER_VERSION))
        REFUSE("NVG_DRIVER_VERSION=%s but this loader was built for %s; rebuild for that release",
               selected, NVG_DEFAULT_DRIVER_VERSION);

    if (dladdr((const void *)locate, &info) && info.dli_fname) {
        if (snprintf(here, sizeof here, "%s", info.dli_fname) >= (int)sizeof here)
            REFUSE("loader path too long");
        char *slash = strrchr(here, '/'); if (slash) *slash = 0;
    }
    if ((e = getenv("NVG_MANIFEST")) && *e) {
        if (snprintf(g_manifest, sizeof g_manifest, "%s", e) >= (int)sizeof g_manifest)
            REFUSE("NVG_MANIFEST path too long");
    } else if (snprintf(g_manifest, sizeof g_manifest, "%s/nvg-closure-%s.manifest", here,
                        NVG_DEFAULT_DRIVER_VERSION) >= (int)sizeof g_manifest) {
        REFUSE("default manifest path too long");
    }
    for (unsigned k = 0; k < NOPT; k++)
        if (snprintf(OS[k].manifest, sizeof OS[k].manifest, "%s/nvg-optional-%s.manifest",
                     here, OSPEC[k].stem) >= (int)sizeof OS[k].manifest)
            REFUSE("optional manifest path too long");
    if (snprintf(NV.path, sizeof NV.path, "%s/libnvg_nvml.dylib", here) >= (int)sizeof NV.path)
        REFUSE("NVML path too long");
    if ((e = getenv("NVG_OPTIONAL_MANIFEST")) && *e) {
        if (snprintf(OS[0].manifest, sizeof OS[0].manifest, "%s", e) >= (int)sizeof OS[0].manifest)
            REFUSE("NVG_OPTIONAL_MANIFEST path too long");
    }
    if ((e = getenv("NVG_DRIVER_DIR")) && *e) {
        if (snprintf(g_dir, sizeof g_dir, "%s", e) >= (int)sizeof g_dir)
            REFUSE("NVG_DRIVER_DIR path too long");
        const char *leaf = strrchr(g_dir, '/');
        leaf = leaf ? leaf + 1 : g_dir;
        if (strcmp(leaf, NVG_DEFAULT_DRIVER_VERSION))
            REFUSE("NVG_DRIVER_DIR must end in /%s, got %s", NVG_DEFAULT_DRIVER_VERSION, g_dir);
    } else if (snprintf(g_dir, sizeof g_dir, "%s/../vendor-local/%s", here,
                        NVG_DEFAULT_DRIVER_VERSION) >= (int)sizeof g_dir) {
        REFUSE("default driver directory path too long");
    }
    return 0;
}

/* The one process allowed a real uid of root (Isaac, 05-dic 07:00Z): Apple's WindowServer, the compositor, which
 * starts as root and runs with the effective uid of _windowserver. All three must hold: the effective uid is
 * _windowserver's, the executable is SkyLight's WindowServer, and the kernel marks the process a platform binary.
 * Any other process with real uid 0, or any process with effective uid 0, is still refused. */
#ifdef __APPLE__
#include <libproc.h>
#include <pwd.h>
int csops(pid_t pid, unsigned int ops, void *useraddr, size_t usersize);
static int windowserver_dropped(void) {
    static const char ws[] = "/System/Library/PrivateFrameworks/SkyLight.framework/Versions/A/Resources/WindowServer";
    struct passwd *pw = getpwnam("_windowserver");
    if (!pw || pw->pw_uid == 0 || geteuid() != pw->pw_uid) return 0;
    char path[PROC_PIDPATHINFO_MAXSIZE];
    if (proc_pidpath(getpid(), path, sizeof path) <= 0 || strcmp(path, ws)) return 0;
    uint32_t flags = 0;
    if (csops(getpid(), 0 /* CS_OPS_STATUS */, &flags, sizeof flags)) return 0;
    return (flags & 0x04000000u /* CS_PLATFORM_BINARY */) != 0;
}
#else
static int windowserver_dropped(void) { return 0; }
#endif

/* When a process crosses its jetsam memory limit the kernel takes a corpse of it on the crossing thread, and on this
 * kernel that thread resumes with its SIMD registers zeroed (measured 2026-12-27: task_generate_corpse alone does it).
 * Loading the driver crosses small limits (com.apple.dock.extra: 15 MB) in the middle of vectorized copies, which then
 * write zeros. The kernel does it once per limit (active, inactive), so cross it here first, with scalar stores in a
 * function of its own (no caller holds a SIMD register across a call). Only when the load is expected to cross it anyway
 * (NVG_PRIME_BELOW: a Metal device raises the footprint's peak by about 100 MB; a plain Vulkan one by about 65 MB).
 * A later change of state to a limit already exceeded is outside the loader. NVG_MEMLIMIT_PRIME=0: off. */
#define NVG_PRIME_BELOW (96ull << 20)
static void __attribute__((noinline)) memlimit_prime(void) {
    const char *off = getenv("NVG_MEMLIMIT_PRIME");
    if (off && !strcmp(off, "0")) return;
    task_vm_info_data_t vi; mach_msg_type_number_t c = TASK_VM_INFO_COUNT;
    if (task_info(mach_task_self(), TASK_VM_INFO, (task_info_t)&vi, &c) || c < TASK_VM_INFO_REV4_COUNT) return;
    uint64_t left = vi.limit_bytes_remaining;   /* 0: no limit, or already over it */
    if (!left || left > NVG_PRIME_BELOW) return;
    size_t n = (size_t)left + (1u << 20);
    unsigned char *p = mmap(NULL, n, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
    if (p == MAP_FAILED) return;
    for (size_t o = 0; o < n; o += PAGE) *(volatile uint64_t *)(void *)(p + o) = 1;
    munmap(p, n);
    note("memory limit crossed at load: %llu bytes were left", (unsigned long long)left);
}
/* a directory that takes a real write (access() says yes for directories a sandbox then refuses) */
static int takes_writes(const char *dir) {
    char probe[PATH_MAX];
    if (mkdir(dir, 0700) && errno != EEXIST) return 0;
    if ((size_t)snprintf(probe, sizeof probe, "%s/.probe.XXXXXX", dir) >= sizeof probe) return 0;
    int fd = mkstemp(probe);
    if (fd < 0) return 0;
    close(fd); unlink(probe);
    return 1;
}
/* NVIDIA's driver keeps its shader disk cache in $XDG_CACHE_HOME/nvidia or $HOME/.cache/nvidia. A sandboxed process
 * (iconservicesagent) or a daemon user without a home cannot write there, and without that cache the driver refuses the
 * keys it has just donated for some pipelines (28-dic: stroke_lines, vk 1000297000; icons came out blank or with the
 * leftovers of another one). Such a process gets the driver's own switch, __GL_SHADER_DISK_CACHE_PATH, pointed at a
 * folder it can write: the user cache folder, else $TMPDIR/TemporaryItems. Guest-only; a host value wins. */
static void driver_cache_default(void) {
    int (*envdef)(const char *, const char *) = dlsym(M.abi, "nvg_guest_env_default");
    if (!envdef || getenv("__GL_SHADER_DISK_CACHE_PATH")) return;
    const char *xdg = getenv("XDG_CACHE_HOME"), *home = getenv("HOME");
    char dir[1024], base[900];
    int n = xdg && *xdg ? snprintf(base, sizeof base, "%s", xdg) : snprintf(base, sizeof base, "%s/.cache", home && *home ? home : "/var/empty");
    if (n > 0 && (size_t)n < sizeof base && (mkdir(base, 0700) == 0 || errno == EEXIST)) {
        snprintf(dir, sizeof dir, "%s/nvidia", base);
        if (takes_writes(dir)) return;   /* the driver's own place */
    }
    for (int i = 0; i < 2; i++) {
        size_t len = confstr(i ? _CS_DARWIN_USER_TEMP_DIR : _CS_DARWIN_USER_CACHE_DIR, base, sizeof base);
        if (!len || len > sizeof base) continue;
        n = snprintf(dir, sizeof dir, "%s%scom.theformidable.nvdriver", base, i ? "TemporaryItems/" : "");
        if (n <= 0 || (size_t)n >= sizeof dir || !takes_writes(dir)) continue;
        if (!envdef("__GL_SHADER_DISK_CACHE_PATH", dir)) note("driver shader cache in %s (its own place takes no writes)", dir);
        return;
    }
    note("driver shader cache: no folder this process can write; some pipelines may be refused");
}
static int load(void) {
    memlimit_prime();
    if (locate()) return -1;
    /* B6: Apple's own platform processes as root too (loginwindow), and the fan helper (native/nvg_root.h) */
    if (nvg_root_refused() || (getuid() == 0 && geteuid() != 0 && !windowserver_dropped()))
        REFUSE("refusing to host the vendor closure as root (only Apple's platform processes and the fan helper may)");
    if (sysconf(_SC_PAGESIZE) != PAGE) REFUSE("page size");
    if (parse_manifest(g_manifest, -1, 0)) return -1;
    char here[PATH_MAX]; Dl_info info;
    if (!dladdr((const void *)load, &info) || !info.dli_fname) REFUSE("dladdr self");
    snprintf(here, sizeof here, "%s", info.dli_fname); char *s = strrchr(here, '/'); if (s) *s = 0;
    char p[PATH_MAX];
    snprintf(p, sizeof p, "%s/libnvg_abi.dylib", here); M.abi = dlopen(p, RTLD_NOW | RTLD_LOCAL);
    snprintf(p, sizeof p, "%s/libnvg_tls.dylib", here); M.tls = dlopen(p, RTLD_NOW | RTLD_LOCAL);
    if (!M.abi || !M.tls) REFUSE("bridge runtime: %s", dlerror());
    int (*pin)(void) = dlsym(M.abi, "nvg_locale_pin_c");
    if (!pin || pin()) REFUSE("locale pin missing (rebuild libnvg_abi)");
    {   /* the driver's data files (/usr/share/nvidia on Linux, e.g. OptiX's nvoptix.bin) are read from the driver directory */
        int (*data)(const char *) = dlsym(M.abi, "nvg_guest_set_data_dir"); const char *dd = nvg_inproc_driver_dir();
        if (data && dd && data(dd)) note("FAILED driver data directory not set (%s)", dd);
    }
    driver_cache_default();
    if (stdio_start()) return -1;
    optional_heads();
    if (each_module(map_module, wanted()) || each_module(relocate, NULL)) return -1;   /* an import needs every base: two steps */
    int (*treg)(unsigned, const void *, size_t, size_t, size_t) = dlsym(M.tls, "nvg_tls_register");
    int (*tfreeze)(void) = dlsym(M.tls, "nvg_tls_freeze");
    if (!treg || !tfreeze) REFUSE("TLS runtime missing");
    for (unsigned i = 0; i < M.nmod; i++) {
        struct module *m = &M.mod[i];
        if (!m->tls_memsz) continue;
        if (m->tls_va + m->tls_filesz > m->span) REFUSE("TLS template range");
        if (treg(m->id, m->base + m->tls_va, m->tls_filesz, m->tls_memsz, m->tls_align)) REFUSE("TLS register %s", m->name);
    }
    if (tfreeze()) REFUSE("TLS freeze");
    if (interpose_open()) return -1;
    if (link_registry()) return -1;
    if (each_module(protect_module, NULL)) return -1;
    for (unsigned i = 0; i < M.nmod; i++) {
        struct module *m = &M.mod[i];
        note("mapped %s base=%p span=0x%llx sha256=%.16s relocations=%llu", m->name, (void *)m->base, (unsigned long long)m->span, m->sha, (unsigned long long)m->count);
    }
    /* NVG_OFFLINE_COMPILE=1 (metal/shader/ws_pipelines on the Mac): the vendor modules are mapped and initialized for
     * NVIDIA's compiler only, which is CPU work; no RM transport is started, so nothing can reach a GPU (a VkInstance
     * made after this finds no device). */
    const char *offline = getenv("NVG_OFFLINE_COMPILE");
    if (!(offline && !strcmp(offline, "1")) && rm_start()) return -1;
    char *argv[2] = { "xnu-nvg-first-exec", NULL }; char *envp[1] = { NULL };
    for (unsigned i = 0; i < M.nmod; i++) {
        struct module *m = &M.mod[i];
        if (!m->init) continue;
        void (*init)(int, char **, char **) = (void (*)(int, char **, char **))(uintptr_t)(m->base + m->init);
        init(1, argv, envp);
        note("init %s returned", m->name);
    }
    struct module *icd = module_by_id(M.icd_module);
    g_gipa = (void (*)(void))(uintptr_t)(icd->base + M.gipa_off);
    g_negotiate = (int32_t (*)(uint32_t *))(uintptr_t)(icd->base + M.negotiate_off);
    if (offline && !strcmp(offline, "1")) { note("offline: ICD not negotiated"); g_gipa = NULL; return 0; }
    uint32_t v = 5; int32_t rc = g_negotiate(&v);
    if (rc || v < 1 || v > 5) REFUSE("ICD negotiation %d version %u", rc, v);
    g_icd_version = v;
    note("icd negotiated version=%u manifest=%.16s", v, M.sha);
    return 0;
}
/* NVG_IO_TRACE=1: the ABI runtime's file, path, syscall and stdio bridges print their first 512 operations each
   (NVG_IO lines on stderr: operation, result, guest errno, path). For finding what a vendor library asks of the
   host and does not get, e.g. why NVIDIA's on-disk shader cache stays empty. */
static void io_trace_on(void) {
    const char *e = getenv("NVG_IO_TRACE");
    if (!e || e[0] != '1' || !M.abi) return;
    static const char *const names[] = { "nvg_fs_trace_enable", "nvg_path_trace_enable", "nvg_syscall_trace_enable",
                                         "nvg_stdio_trace_enable", "nvg_device_trace_enable", "nvg_consumer_trace_enable",
                                         "nvg_system_trace_enable" };
    for (unsigned i = 0; i < sizeof names / sizeof names[0]; i++) {
        void (*fn)(void) = (void (*)(void))dlsym(M.abi, names[i]);
        if (fn) fn();
        note("io trace %s %s", names[i], fn ? "on" : "absent");
    }
}
static void once(void) { g_state = load() ? -1 : 1; if (g_state < 0) note("REFUSED %s", g_error); else io_trace_on(); }
int nvg_inproc_load(void) { pthread_once(&g_once, once); return g_state > 0 ? 0 : -1; }
int nvg_inproc_load_for(const char *soname) { g_want = soname; return nvg_inproc_load(); }   /* read during the load only, which every caller waits for */
void *nvg_inproc_gipa(void) { return nvg_inproc_load() ? NULL : (void *)g_gipa; }
uint32_t nvg_inproc_icd_version(void) { return g_icd_version; }
void *nvg_inproc_abi_symbol(const char *name) { return M.abi ? dlsym(M.abi, name) : NULL; }

/* S3 (nvg_s3_compile.c) calls NVIDIA's compiler entry points directly, as the ICD does: the address of an exported
 * symbol of a mapped base module, by file name or soname; NULL before the load or for anything else. */
void *nvg_inproc_export(const char *module, const char *symbol) {
    if (!module || !symbol || nvg_inproc_load()) return NULL;
    for (unsigned i = 0; i < M.nmod; i++) {
        struct module *m = &M.mod[i];
        if (strcmp(m->name, module) && strcmp(m->soname, module)) continue;
        for (size_t k = 0; k < m->nexp; k++)
            if (!strcmp(m->exp[k].name, symbol)) return m->base + m->exp[k].value;
        return NULL;
    }
    return NULL;
}

int nvg_inproc_owner(const void *address, const char **module, uint64_t *offset) {
    if (g_state <= 0) return 0;
    for (unsigned i = 0; i < M.nmod; i++) {
        const unsigned char *b = M.mod[i].base;
        if ((const unsigned char *)address >= b && (const unsigned char *)address < b + M.mod[i].span) {
            if (module) *module = M.mod[i].name;
            if (offset) *offset = (uint64_t)((const unsigned char *)address - b);
            return 1;
        }
    }
    for (unsigned k = 0; k < NOPT; k++)
        if (OS[k].state == 2 && (const unsigned char *)address >= OPTM[k].base && (const unsigned char *)address < OPTM[k].base + OPTM[k].span) {
            if (module) *module = OPTM[k].name;
            if (offset) *offset = (uint64_t)((const unsigned char *)address - OPTM[k].base);
            return 1;
        }
    return 0;
}

/* Stage 146: state of the optional module, fresh on every call (identity is cached once). */
static const char *const ostate[] = { "absent", "deferred", "loaded", "refused", "disabled" };
int nvg_inproc_optional(char *out, size_t cap) {   /* one JSON object per slot, comma separated; refused_calls are process-wide */
    char refusals[512] = "";
    int (*rf)(char *, size_t) = M.abi ? (int (*)(char *, size_t))dlsym(M.abi, "nvg_optional_refusals") : NULL;
    if (rf) rf(refusals, sizeof refusals);
    size_t n = 0;
    for (unsigned k = 0; k < NOPT; k++) {
        int w = snprintf(out + n, n < cap ? cap - n : 0, "%s{\"slot\":\"%s\",\"name\":\"%s\",\"soname\":\"%s\",\"state\":\"%s\",\"manifest_sha256\":\"%s\",\"sha256\":\"%s\",\"base\":\"%p\","
                         "\"load_ms\":%.1f,\"triggers\":%u,\"refused_calls\":{%s},\"error\":\"%s\"}", k ? "," : "",
                         OSPEC[k].stem, OPTM[k].name, OPTM[k].soname, ostate[OS[k].state], OS[k].sha, OPTM[k].sha, OS[k].state == 2 ? (void *)OPTM[k].base : NULL,
                         OS[k].load_ms, OS[k].triggers, refusals, OS[k].error);
        if (w > 0) n += (size_t)w;
    }
    char facts[2048] = "null";
    int (*describe)(char *, size_t) = NV.dl ? (int (*)(char *, size_t))dlsym(NV.dl, "nvg_nvml_describe") : NULL;
    if (describe && describe(facts, sizeof facts) >= (int)sizeof facts) snprintf(facts, sizeof facts, "\"truncated\"");
    int w = snprintf(out + n, n < cap ? cap - n : 0, ",{\"slot\":\"nvml\",\"name\":\"libnvg-nvml.so.1\",\"soname\":\"libnvidia-ml.so.1\",\"state\":\"%s\",\"sha256\":\"%s\","
                     "\"load_ms\":%.1f,\"triggers\":%u,\"nvml\":%s,\"error\":\"%s\"}", ostate[NV.state], NV.sha, NV.load_ms, NV.triggers, facts, NV.error);
    if (w > 0) n += (size_t)w;
    return (int)n;
}

int nvg_inproc_identity(char *out, size_t cap) {
    if (nvg_inproc_load()) return snprintf(out, cap, "{\"backend\":\"nvidia-proprietary\",\"state\":\"refused\",\"error\":\"%s\"}", g_error);
    size_t n = 0;
#define PUT(...) do { int k = snprintf(out + n, n < cap ? cap - n : 0, __VA_ARGS__); if (k > 0) n += (size_t)k; } while (0)
    PUT("{\"backend\":\"nvidia-proprietary\",\"state\":\"ready\",\"facade\":\"xnu-nvg libnvg_vulkan stage145\",\"driver\":\"%s\",\"rm_version\":\"%s\","
        "\"pci\":\"%04x:%04x\",\"gpu_id\":%u,\"icd_interface\":%u,\"manifest_sha256\":\"%s\",\"nvk\":false,\"nak\":false,\"modules\":[",
        M.driver, g_rm_version, g_card.vendor, g_card.device, g_card.gpu_id, g_icd_version, M.sha);
    for (unsigned i = 0; i < M.nmod; i++)
        PUT("%s{\"name\":\"%s\",\"sha256\":\"%s\",\"base\":\"%p\",\"span\":%llu}", i ? "," : "", M.mod[i].name, M.mod[i].sha, (void *)M.mod[i].base, (unsigned long long)M.mod[i].span);
    PUT("]");
    { char opt[65536]; nvg_inproc_optional(opt, sizeof opt); PUT(",\"optional\":[%s]", opt); }
    if (g_ip.fn) PUT(",\"interpose\":{\"path\":\"%s\",\"sha256\":\"%s\",\"replaced\":%u}", g_ip.path, g_ip.sha, g_ip.replaced);
    PUT("}");
    return (int)n;
}
