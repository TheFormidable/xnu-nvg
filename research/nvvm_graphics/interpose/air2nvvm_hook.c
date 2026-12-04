/* air2nvvm interposer for the stage-145 in-process loader (NVG_LINK_INTERPOSE).
 *
 * The loader calls nvg_interpose_v1(module, name, real, &replacement) for every export before it registers it.
 * This hook replaces only libnvidia-glvkspirv's name lookup (__nvvm_p9Q27wN5qg), which the ICD asks for the GLV*
 * entry points by name. Every function the lookup hands out is wrapped by a forwarder that calls the real one;
 * two of them do more:
 *
 *   GLVLowerToNVVMIR(req, in, out)            records the entry name, execution model and SPIR-V of the shader
 *   GLVCompileNVVMIRToUCode(req, creq, res)   capture: serializes the driver's own GLVC (GLVSerializeGLVC) and
 *                                             saves it, the req/creq words and the NVuc it compiled;
 *                                             substitute: if the shader is in the map, deserializes air2nvvm's
 *                                             GLVC (GLVDeserializeGLVC) into a fresh request and compiles that
 *                                             with the same compiler into the driver's own result
 *
 * The vendor image is never written: the replacement lookup is a host function, the real entry points are called
 * as they are. Nothing is faked: a substitution that does not deserialize or compile returns NVIDIA's error code to
 * the driver, so the pipeline fails visibly instead of falling back.
 *
 * Environment:
 *   NVG_AIR2NVVM_DIR=dir      capture directory (each compile: N-<model>-<entry>.{spv,icd.glvc,state.txt,*.nvuc})
 *   NVG_AIR2NVVM_MAP=file     substitution map, lines "<model> <entry> <glvc path>" (model 0 vertex, 4 fragment,
 *                             5 compute, * any; entry as the SPIR-V names it, fnv:<16 hex> for the FNV-1a of the
 *                             SPIR-V a capture logged, spv:<name> for a SPIR-V whose literal strings
 *                             (OpEntryPoint, OpName) hold that name, or * any)
 *   NVG_AIR2NVVM_SPLICE=list  what the substituted GLVC takes from the driver's own GLVC of the same shader:
 *                             dp, cgopts, opt (glvOptLevel and glvDebugInfoLevel), local (localSizeX/Y/Z);
 *                             records (the type-record words in which the ICD's lowering wrote where the pipeline
 *                             layout put each resource, matched by class/set/binding, push members by index);
 *                             layout (the same words computed from the descriptor layout Lower was given and the
 *                             rules in NVG_AIR2NVVM_RULES, layout_resolve.h: the path without the driver's GLVC;
 *                             with records too, only compared with the driver's and logged as layout-check);
 *                             default "dp,cgopts,opt,local,records"; "none" keeps air2nvvm's GLVC as packed
 *                             state (only the pipeline-state keys of dp and cgopts, for a GLVC that carries
 *                             its own dp/cgopts from tools/dp_template.py; the register targets per CTA count are
 *                             recomputed from the workgroup size)
 *   NVG_AIR2NVVM_RULES=file   rules for "layout" (tools/derive_resolved.py --no-lower --c-rules)
 *   NVG_AIR2NVVM_MODE=n       the compile mode of a substituted GLVC (req+0x208), default 3 (SOLID complete, the
 *                             dialect air2nvvm writes); the driver's own compiles use 1 (SOLID partial)
 *   NVG_AIR2NVVM_TRACE=1      one line per GLV* call
 *   NVG_AIR2NVVM_LOWERDUMP=1  with _DIR: also N-<model>-<entry>.lower.txt (the lowering input as the ICD passed it:
 *                             the 0x88 bytes Lower reads, the knob string at +0x60 and every non-zero 0x90-byte entry
 *                             of the descriptor layout at +0x48) and N-...lower.glvc (the GLVC serialized right after
 *                             Lower returns, before the ICD touches the module again), to tell where the resolved
 *                             record words come from. Read-only; no effect on what the driver compiles
 * Log lines go to stderr prefixed "AIR2NVVM".
 */
#include <pthread.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "layout_resolve.h"

typedef void *(*lookup_fn)(const char *);
typedef uintptr_t (*fwd_t)(uintptr_t, uintptr_t, uintptr_t, uintptr_t, uintptr_t, uintptr_t);

static lookup_fn g_real_lookup;
static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static unsigned g_seq;

static void logf_(const char *fmt, ...) {
    char line[1024]; va_list ap; va_start(ap, fmt); vsnprintf(line, sizeof line, fmt, ap); va_end(ap);
    fprintf(stderr, "AIR2NVVM %s\n", line);
}
static const char *env(const char *k) { const char *v = getenv(k); return v && *v ? v : NULL; }

/* ---------- forwarders for every name the lookup returns ---------- */
#define NFWD 40
static struct { char name[64]; void *real; } g_fwd[NFWD];
static unsigned g_nfwd;
static uintptr_t forward(unsigned i, uintptr_t a, uintptr_t b, uintptr_t c, uintptr_t d, uintptr_t e, uintptr_t f) {
    uintptr_t r = ((fwd_t)g_fwd[i].real)(a, b, c, d, e, f);
    if (env("NVG_AIR2NVVM_TRACE")) logf_("call %s(%#lx, %#lx, %#lx) -> %#lx", g_fwd[i].name, (unsigned long)a, (unsigned long)b, (unsigned long)c, (unsigned long)r);
    return r;
}
#define F(i) static uintptr_t fwd##i(uintptr_t a, uintptr_t b, uintptr_t c, uintptr_t d, uintptr_t e, uintptr_t f) { return forward(i, a, b, c, d, e, f); }
F(0) F(1) F(2) F(3) F(4) F(5) F(6) F(7) F(8) F(9) F(10) F(11) F(12) F(13) F(14) F(15) F(16) F(17) F(18) F(19)
F(20) F(21) F(22) F(23) F(24) F(25) F(26) F(27) F(28) F(29) F(30) F(31) F(32) F(33) F(34) F(35) F(36) F(37) F(38) F(39)
static const fwd_t g_thunk[NFWD] = { fwd0, fwd1, fwd2, fwd3, fwd4, fwd5, fwd6, fwd7, fwd8, fwd9, fwd10, fwd11, fwd12, fwd13,
    fwd14, fwd15, fwd16, fwd17, fwd18, fwd19, fwd20, fwd21, fwd22, fwd23, fwd24, fwd25, fwd26, fwd27, fwd28, fwd29, fwd30,
    fwd31, fwd32, fwd33, fwd34, fwd35, fwd36, fwd37, fwd38, fwd39 };

/* ---------- the shader the current thread lowered last ---------- */
struct shader { int valid; unsigned model; char entry[128]; uint64_t spv_hash; size_t spv_len; uintptr_t module; const char *sub; unsigned char *spv;
                unsigned char *early; size_t early_len; char *lowerdump; struct lr_layout layout; uint32_t *layout_mem; };
static uint32_t g_last_sm;   /* creq+0x10 of the last compile: GLVSerializeGLVC needs it */
static __thread struct shader t_last;

static uint64_t fnv1a(const unsigned char *p, size_t n) {
    uint64_t h = 0xcbf29ce484222325ull;
    for (size_t i = 0; i < n; i++) { h ^= p[i]; h *= 0x100000001b3ull; }
    return h;
}

static const char *mapped(const struct shader *s, const unsigned char *spv);
typedef int (*lower_fn)(void *, void *, void *);
typedef int (*compile_fn)(void *, void *, void *);
typedef void (*sglvc_fn)(void *, void *);
typedef int (*dglvc_fn)(void *, void *, void *);

static void *host_alloc(void *ctx, size_t n);
/* NVG_AIR2NVVM_LOWERDUMP: what Lower read (fields found by tracing Lower on the CPU: in+0x0..0x87, the string at
 * in+0x60, the layout at in+0x48: u32 nsets at +4, u32 count[i] at +8+4i, entry array pointer[i] at +0x88+8i,
 * entries of 0x90 bytes) and the GLVC as Lower left it */
static void lower_dump(struct shader *s, void *req, void *in, void *out, int rc) {
    size_t cap = 4 << 20, n = 0; char *t = malloc(cap);  /* n8 cut set 0 at binding 186 with 64 KiB */ if (!t) return;
#define P(...) do { if (n < cap) n += (size_t)snprintf(t + n, cap - n, __VA_ARGS__); } while (0)
    const unsigned char *i = in;
    for (unsigned o = 0; o < 0x88; o += 8) { uint64_t v; memcpy(&v, i + o, 8); if (v) P("in+0x%03x = 0x%016llx\n", o, (unsigned long long)v); }
    const char *knobs = *(const char *const *)(i + 0x60);
    if (knobs) P("in+0x60 string \"%.*s\"\n", 2000, knobs);
    const unsigned char *lay = *(const unsigned char *const *)(i + 0x48);
    if (lay) {
        uint32_t nsets = *(const uint32_t *)(lay + 4);
        P("layout nsets %u\n", nsets);
        for (uint32_t k = 0; k < nsets && k < 32; k++) {
            uint32_t cnt = *(const uint32_t *)(lay + 8 + 4 * k);
            const unsigned char *e = *(const unsigned char *const *)(lay + 0x88 + 8 * k);
            P("layout set %u count %u%s\n", k, cnt, e ? "" : " (no entries)");
            for (uint32_t b = 0; e && b < cnt && b < 4096; b++) {
                const unsigned char *x = e + 0x90 * b; int nz = 0;
                for (unsigned o = 0; o < 0x90; o++) nz |= x[o];
                if (!nz) continue;
                P("layout set %u binding %u:", k, b);
                for (unsigned o = 0; o < 0x90; o += 4) P(" %08x", *(const uint32_t *)(x + o));
                P("\n");
            }
        }
    }
#undef P
    s->lowerdump = t;
    sglvc_fn ser = (sglvc_fn)g_real_lookup("GLVSerializeGLVC");
    if (!rc && ser && g_last_sm) {
        unsigned char *fc = calloc(1, 0x200);
        if (fc) {
            *(void **)fc = out; *(void **)(fc + 8) = *(void **)((unsigned char *)out + 0x20); *(uint32_t *)(fc + 0x10) = g_last_sm;
            void *a0[4] = { req, 0, fc, (void *)host_alloc }, *a1[2] = { 0, 0 };
            ser(a0, a1);
            s->early = a1[0]; s->early_len = (size_t)(uintptr_t)a1[1];
            free(fc);
        }
    }
}

/* the descriptor layout Lower was given (in+0x48: u32 nsets at +4, u32 count[i] at +8+4i, entries pointer[i] at
 * +0x88+8i, entries of 0x90 bytes), kept for a substituted shader: the 36 words of each entry, for layout_resolve.h */
static void copy_layout(struct shader *s, const unsigned char *in) {
    const unsigned char *lay = *(const unsigned char *const *)(in + 0x48);
    if (!lay) return;
    uint32_t nsets = *(const uint32_t *)(lay + 4), total = 0;
    if (nsets > 32) nsets = 32;
    for (uint32_t k = 0; k < nsets; k++) {
        uint32_t c = *(const uint32_t *)(lay + 8 + 4 * k);
        if (*(const void *const *)(lay + 0x88 + 8 * k) && c <= 65536) total += c;
    }
    uint32_t *m = calloc(total ? total : 1, 36 * sizeof *m), at = 0;
    if (!m) return;
    s->layout.nsets = nsets; s->layout_mem = m;
    for (uint32_t k = 0; k < nsets; k++) {
        uint32_t c = *(const uint32_t *)(lay + 8 + 4 * k);
        const unsigned char *e = *(const unsigned char *const *)(lay + 0x88 + 8 * k);
        if (!e || c > 65536) continue;
        s->layout.count[k] = c; s->layout.entries[k] = m + 36u * at;
        for (uint32_t b = 0; b < c; b++) memcpy(m + 36u * (at + b), e + 0x90u * b, 36 * sizeof *m);
        at += c;
    }
}

static int w_lower(void *req, void *in, void *out) {
    lower_fn real = (lower_fn)g_real_lookup("GLVLowerToNVVMIR");
    int rc = real(req, in, out);
    unsigned char *i = in;
    struct shader s = {0};
    s.valid = 1;
    s.model = *(uint32_t *)(i + 0x78);
    const char *e = *(const char **)(i + 0x70);
    snprintf(s.entry, sizeof s.entry, "%s", e ? e : "");
    const unsigned char *spv = *(const unsigned char **)(i + 0); s.spv_len = *(uint64_t *)(i + 8);
    s.spv_hash = spv && s.spv_len < (64u << 20) ? fnv1a(spv, s.spv_len) : 0;
    s.module = *(uintptr_t *)((unsigned char *)out + 0x20);
    s.sub = s.spv_hash ? mapped(&s, spv) : NULL;
    if (s.spv_hash && env("NVG_AIR2NVVM_DIR") && (s.spv = malloc(s.spv_len))) memcpy(s.spv, spv, s.spv_len);
    if (env("NVG_AIR2NVVM_DIR") && env("NVG_AIR2NVVM_LOWERDUMP")) lower_dump(&s, req, in, out, rc);
    if (s.sub) copy_layout(&s, in);
    free(t_last.spv); free(t_last.early); free(t_last.lowerdump); free(t_last.layout_mem);
    t_last = s;
    logf_("lower model=%u entry=%s spirv=%zu bytes fnv=%016llx rc=%d", s.model, s.entry, s.spv_len, (unsigned long long)s.spv_hash, rc);
    return rc;
}

/* ---------- GLVC and YAML helpers ---------- */
static void *host_alloc(void *ctx, size_t n) { (void)ctx; return malloc(n); }

static unsigned char *read_file(const char *path, size_t *len) {
    FILE *f = fopen(path, "rb"); if (!f) return NULL;
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    unsigned char *b = n > 0 ? malloc((size_t)n) : NULL;
    if (!b || fread(b, 1, (size_t)n, f) != (size_t)n) { free(b); fclose(f); return NULL; }
    fclose(f); *len = (size_t)n; return b;
}
static void write_file(const char *path, const void *p, size_t n) {
    FILE *f = fopen(path, "wb"); if (!f) { logf_("cannot write %s", path); return; }
    fwrite(p, 1, n, f); fclose(f);
}
/* a GLVC v4 blob: 24-byte header, NUL-terminated YAML, tables, bitcode (header word 3 is its length) */
struct glvc { const unsigned char *b; size_t n, yaml_end; };
static int glvc_parse(const unsigned char *b, size_t n, struct glvc *g) {
    if (n < 25 || *(const uint32_t *)b != 4) return -1;
    const unsigned char *z = memchr(b + 24, 0, n - 24);
    if (!z || *(const uint32_t *)(b + 12) > n) return -1;
    g->b = b; g->n = n; g->yaml_end = (size_t)(z - b);
    return 0;
}
/* [start, end) of the top-level YAML section "key:" in s, or -1 */
static int section(const char *s, size_t n, const char *key, size_t *a, size_t *z) {
    size_t k = strlen(key);
    for (size_t i = 0; i < n;) {
        const char *eol = memchr(s + i, '\n', n - i);
        size_t next = eol ? (size_t)(eol - s) + 1 : n;
        if (i + k + 1 <= n && !strncmp(s + i, key, k) && s[i + k] == ':') {
            size_t j = i;
            for (;;) {
                const char *nl = memchr(s + j, '\n', n - j);
                j = nl ? (size_t)(nl - s) + 1 : n;
                if (j >= n || (s[j] != ' ' && s[j] != '\n')) break;
            }
            *a = i; *z = j; return 0;
        }
        i = next;
    }
    return -1;
}
/* the value of "  key:" (first match, any indentation) as the text after the colon up to the newline */
static int field(const char *s, size_t n, const char *key, size_t *a, size_t *z) {
    size_t k = strlen(key);
    for (size_t i = 0; i + k + 1 < n; i++) {
        if ((i == 0 || s[i - 1] == '\n' || s[i - 1] == ' ') && !strncmp(s + i, key, k) && s[i + k] == ':') {
            size_t ls = i; while (ls > 0 && s[ls - 1] == ' ') ls--;
            if (ls && s[ls - 1] != '\n') continue;
            size_t v = i + k + 1;
            const char *nl = memchr(s + v, '\n', n - v);
            *a = v; *z = nl ? (size_t)(nl - s) : n; return 0;
        }
    }
    return -1;
}
struct buf { char *p; size_t n, cap; };
static void put(struct buf *b, const void *p, size_t n) {
    if (b->n + n + 1 > b->cap) { b->cap = (b->n + n + 1) * 2; b->p = realloc(b->p, b->cap); }
    memcpy(b->p + b->n, p, n); b->n += n; b->p[b->n] = 0;
}
/* replace [a, z) of *y with r */
static void splice(struct buf *y, size_t a, size_t z, const char *r, size_t rn) {
    struct buf o = {0};
    put(&o, y->p, a); put(&o, r, rn); put(&o, y->p + z, y->n - z);
    free(y->p); *y = o;
}
static int has(const char *list, const char *w) {
    size_t k = strlen(w);
    for (const char *p = list; (p = strstr(p, w)); p += k)
        if ((p == list || p[-1] == ',') && (p[k] == 0 || p[k] == ',')) return 1;
    return 0;
}
/* [start, end) of the block of top-level key "  key:" inside section sec (its line and the deeper lines after it) */
static int key_block(const char *s, size_t n, const char *sec, const char *key, size_t *a, size_t *z) {
    size_t sa, sz, k = strlen(key);
    if (section(s, n, sec, &sa, &sz)) return -1;
    for (size_t i = sa; i < sz;) {
        const char *eol = memchr(s + i, '\n', sz - i);
        size_t next = eol ? (size_t)(eol - s) + 1 : sz;
        if (i + 2 + k + 1 <= sz && s[i] == ' ' && s[i + 1] == ' ' && !strncmp(s + i + 2, key, k) && s[i + 2 + k] == ':') {
            size_t j = next;
            while (j < sz && s[j] == ' ' && j + 2 < sz && s[j + 1] == ' ' && s[j + 2] == ' ') {
                const char *nl = memchr(s + j, '\n', sz - j);
                j = nl ? (size_t)(nl - s) + 1 : sz;
            }
            *a = i; *z = j; return 0;
        }
        i = next;
    }
    return -1;
}
/* the register limit per thread for 1..n resident CTAs as the driver writes it for sm_120 (tools/dp_template.py
 * cta_reg_targets: 4 partitions of 16K registers, at most 48 warps and 24 CTAs per SM, rounded down to 8, cap 255) */
static size_t cta_reg_targets(uint32_t threads, char *out, size_t cap) {
    uint32_t warps = threads ? (threads + 31) / 32 : 1, n = 48 / warps < 24 ? 48 / warps : 24;
    size_t k = (size_t)snprintf(out, cap, "  numCtaRegTargets: 0x%08X\n  ctaRegTargets:\n", n);
    for (uint32_t c = 1; c <= n && k < cap; c++) {
        uint32_t part = (warps * c + 3) / 4, r = 16384 / (32 * part) / 8 * 8;
        k += (size_t)snprintf(out + k, cap - k, "    - %u\n", r > 255 ? 255 : r);
    }
    return k < cap ? k : cap - 1;
}
/* our GLVC with the chosen parts of the driver's YAML; returns a malloc'd blob */
/* The words of a 264-byte type record in which the ICD's SPIR-V lowering writes where the pipeline layout put the
 * resource (descriptor kind, constant bank / heap location; words 26 of composites are the member count and stay
 * ours). Without them NVIDIA's compiler cannot place a storage buffer or a push member (CONTRACT.md §11e). */
static const unsigned resolved_words[] = { 3, 26, 27, 28, 29, 38, 39, 40, 41, 42, 43, 44 };
static int rec_key(const uint32_t *w, uint32_t k[4]) {
    uint32_t cls = w[2] & 0xffff;
    if (cls == 0x2200) { k[0] = 0x2200; k[1] = w[10]; k[2] = k[3] = 0; return 0; }       /* push member, by index */
    if (cls == 0x2010) { k[0] = 0x2010; k[1] = k[2] = k[3] = 0; return 0; }              /* push block */
    if (w[12] == 0xffffffffu || w[21] == 0xffffffffu) return -1;                         /* not a bound resource */
    k[0] = cls & ~0x40u; k[1] = w[21]; k[2] = w[12]; k[3] = w[1]; return 0;
}
/* indices of the threadgroup array records (class bits 0, shared, variable, array); the element record follows each */
static uint32_t shared_arrays(const unsigned char *t, uint32_t n, uint32_t *out, uint32_t cap) {
    uint32_t m = 0;
    for (uint32_t i = 0; i + 1 < n && m < cap; i++) {
        const uint32_t *w = (const uint32_t *)(t + 264u * i);
        if ((w[2] & 0xffff) == 0 && (w[2] & 0x20000) && (w[2] & 0x100000) && w[1] == 2) out[m++] = i;
    }
    return m;
}
/* ours: n_ours type records (patched in place); icd: the driver's GLVC records. -1 if one of ours has no counterpart:
 * the pipeline layout does not have that resource, and compiling it would read a descriptor nobody wrote. */
static int resolve_records(unsigned char *ours, uint32_t n_ours, const unsigned char *icd, uint32_t n_icd, char *note, size_t cap) {
    unsigned copied = 0;
    for (uint32_t i = 0; i < n_ours; i++) {
        uint32_t *w = (uint32_t *)(ours + 264u * i), k[4], kd[4];
        if (rec_key(w, k)) continue;
        const uint32_t *d = NULL;
        for (uint32_t j = 0; j < n_icd && !d; j++) {
            const uint32_t *x = (const uint32_t *)(icd + 264u * j);
            if (!rec_key(x, kd) && !memcmp(k, kd, sizeof k)) d = x;
        }
        if (!d) { snprintf(note, cap, "records: no driver record for class 0x%x set %u binding %u", k[0], k[1], k[2]); return -1; }
        for (unsigned r = 0; r < sizeof resolved_words / sizeof *resolved_words; r++) {
            unsigned x = resolved_words[r];
            if (x == 26 && (w[1] == 1 || w[1] == 2)) continue;
            if (w[x] != d[x]) { w[x] = d[x]; copied++; }
        }
        if (w[1] == 2 && w[31] != d[31]) { w[31] = d[31]; copied++; }   /* a bound array's element stride (heap image[]: 4) */
    }
    /* threadgroup arrays are not bound: the n-th of ours (air2nvvm's [N x u32]) takes array word 31 and element word 26
     * from the n-th of the driver's, which must have the same size and 4-byte scalar elements (CONTRACT.md §11f) */
    uint32_t so[64], sd[64], nso = shared_arrays(ours, n_ours, so, 64), nsd = shared_arrays(icd, n_icd, sd, 64);
    if (nso != nsd) { snprintf(note, cap, "records: %u threadgroup arrays here, %u in the driver GLVC", nso, nsd); return -1; }
    for (uint32_t k = 0; k < nso; k++) {
        uint32_t *a = (uint32_t *)(ours + 264u * so[k]), *e = a + 66;
        const uint32_t *da = (const uint32_t *)(icd + 264u * sd[k]), *de = da + 66;
        if (a[22] != da[22] || de[1] != 0 || de[22] != 4 || de[23] != 4) {
            snprintf(note, cap, "records: threadgroup array #%u: %u bytes of words here, driver %u bytes of %u-byte elements", k, a[22], da[22], de[22]);
            return -1;
        }
        if (!da[31] || !de[26]) {  /* the ICD did not resolve it: the access chain would be deleted (§11f) */
            snprintf(note, cap, "records: threadgroup array #%u has no resolved words in the driver GLVC", k);
            return -1;
        }
        if (a[31] != da[31]) { a[31] = da[31]; copied++; }
        if (e[26] != de[26]) { e[26] = de[26]; copied++; }
    }
    snprintf(note, cap, "records(%u words) ", copied);
    return 0;
}
static struct lr_rules g_rules; static int g_rules_loaded;
/* "layout": our type records' resolved words from the pipeline layout and the rules (NVG_AIR2NVVM_RULES), not from
 * the driver's GLVC. With "records" too, the driver's words are used and the layout's are only compared with them. */
static int layout_records(unsigned char *t, uint32_t n, const struct shader *s, int check_only, char *note, size_t cap) {
    pthread_mutex_lock(&g_lock);
    if (!g_rules_loaded) {
        g_rules_loaded = 1;
        if (!env("NVG_AIR2NVVM_RULES") || lr_load(env("NVG_AIR2NVVM_RULES"), &g_rules)) logf_("rules %s: cannot load", env("NVG_AIR2NVVM_RULES") ? env("NVG_AIR2NVVM_RULES") : "(NVG_AIR2NVVM_RULES unset)");
        else logf_("rules %s: %zu, %zu pipeline layouts", env("NVG_AIR2NVVM_RULES"), g_rules.n, g_rules.nfp);
    }
    pthread_mutex_unlock(&g_lock);
    if (!g_rules.n) { snprintf(note, cap, "layout: no rules loaded"); return -1; }
    if (!s->layout_mem) { snprintf(note, cap, "layout: Lower was given no descriptor layout"); return -1; }
    uint32_t *r = malloc(n ? 264u * n : 1);
    if (!r) return -1;
    memcpy(r, t, 264u * n);
    int k = lr_resolve(r, n, s->model, &s->layout, &g_rules, note, cap);
    if (k >= 0 && check_only) {
        unsigned d = 0;
        for (uint32_t i = 0; i < 66u * n; i++) d += r[i] != ((const uint32_t *)t)[i];
        snprintf(note, cap, "layout-check(%u words differ from the driver's) ", d);
    } else if (k >= 0) {
        memcpy(t, r, 264u * n);
        snprintf(note, cap, "layout(%d words) ", k);
    }
    free(r);
    return k < 0 && !check_only ? -1 : 0;
}

static unsigned char *splice_glvc(const struct glvc *ours, const struct glvc *icd, const struct shader *s, const char *what, size_t *len, char *note, size_t notecap) {
    struct buf y = {0};
    put(&y, ours->b + 24, ours->yaml_end - 24);
    const char *t = (const char *)icd->b + 24; size_t tn = icd->yaml_end - 24;
    size_t a, z, ta, tz; note[0] = 0;
    static const char *secs[] = { "dp", "cgopts" };
    for (unsigned k = 0; k < 2; k++)
        if (has(what, secs[k]) && !section(y.p, y.n, secs[k], &a, &z) && !section(t, tn, secs[k], &ta, &tz)) {
            splice(&y, a, z, t + ta, tz - ta);
            snprintf(note + strlen(note), notecap - strlen(note), "%s ", secs[k]);
        }
    /* dp fields that stay air2nvvm's: glvSOLIDVersion (the driver's dp says GLVSOLID_Partial for its own SPIR-V
     * lowering); canReplaceConstantDepth (false in air2nvvm's GLVC: with the driver's true, the compiler drops a
     * constant fragment depth from the NVuc and the substituted pipeline lost it, MetalTest discard_depth_export
     * in window n8; with false the NVuc writes it, SPH depth bit and register) */
    {
        static const char *keepk[] = { "glvSOLIDVersion", "canReplaceConstantDepth" };
        const char *o = (const char *)ours->b + 24; size_t on = ours->yaml_end - 24;
        for (unsigned k = 0; k < 2; k++)
            if (has(what, "dp") && !field(o, on, keepk[k], &ta, &tz) && !field(y.p, y.n, keepk[k], &a, &z)) {
                char keep[96]; size_t kn = tz - ta < sizeof keep ? tz - ta : sizeof keep - 1;
                memcpy(keep, o + ta, kn); splice(&y, a, z, keep, kn);
            }
    }
    static const char *opt[] = { "glvOptLevel", "glvDebugInfoLevel" }, *local[] = { "localSizeX", "localSizeY", "localSizeZ" };
    for (unsigned k = 0; k < 2 && has(what, "opt"); k++)
        if (!field(y.p, y.n, opt[k], &a, &z) && !field(t, tn, opt[k], &ta, &tz)) {
            splice(&y, a, z, t + ta, tz - ta); snprintf(note + strlen(note), notecap - strlen(note), "%s ", opt[k]);
        }
    for (unsigned k = 0; k < 3 && has(what, "local"); k++)
        if (!field(y.p, y.n, local[k], &a, &z) && !field(t, tn, local[k], &ta, &tz)) {
            splice(&y, a, z, t + ta, tz - ta); snprintf(note + strlen(note), notecap - strlen(note), "%s ", local[k]);
        }
    /* "state": only the pipeline-state keys of the driver's dp and cgopts (render targets and blend, fragment
     * output mask, outputs the next stage reads, vertex mode); everything else in ours stays: the device template
     * and our shader's keys (tools/dp_template.py). The register targets follow the pipeline's workgroup size. */
    if (has(what, "state")) {
        static const char *const st[][2] = { {"dp", "perSampleShading"}, {"dp", "fragmentOutputMask"}, {"dp", "numDeadOutputMask"}, {"dp", "deadOutputMask"},
            {"dp", "blendOptMode"}, {"dp", "blendOptNumParams"}, {"dp", "blendOptParams"}, {"dp", "blendOptHasDepthStencilWrites"},
            {"cgopts", "vertexMode"}, {"dp", "meshUsesTaskShader"} };
        unsigned nst = 0;
        for (unsigned k = 0; k < sizeof st / sizeof *st; k++)
            if (!key_block(y.p, y.n, st[k][0], st[k][1], &a, &z) && !key_block(t, tn, st[k][0], st[k][1], &ta, &tz)) {
                char *v = malloc(tz - ta); if (!v) continue;
                memcpy(v, t + ta, tz - ta); splice(&y, a, z, v, tz - ta); free(v); nst++;
            }
        size_t ca, cz;
        if (!key_block(y.p, y.n, "cgopts", "numCtaRegTargets", &a, &z) && !key_block(y.p, y.n, "cgopts", "ctaRegTargets", &ca, &cz) && cz > a && ca >= z) {
            uint32_t ls[3] = {1, 1, 1}; char num[32];
            for (unsigned k = 0; k < 3; k++)
                if (!field(y.p, y.n, local[k], &ta, &tz) && tz - ta < sizeof num) { memcpy(num, y.p + ta, tz - ta); num[tz - ta] = 0; ls[k] = (uint32_t)strtoul(num, NULL, 0); }
            char regs[512]; size_t rn = cta_reg_targets(ls[0] * ls[1] * ls[2], regs, sizeof regs);
            splice(&y, a, cz, regs, rn);
        }
        snprintf(note + strlen(note), notecap - strlen(note), "state(%u keys) ", nst);
    }
    size_t rest = ours->n - ours->yaml_end;   /* NUL, tables, bitcode */
    *len = 24 + y.n + rest;
    unsigned char *out = malloc(*len);
    memcpy(out, ours->b, 24); memcpy(out + 24, y.p, y.n); memcpy(out + 24 + y.n, ours->b + ours->yaml_end, rest);
    free(y.p);
    if (has(what, "records")) {
        int r = resolve_records(out + 24 + y.n + 1, *(const uint32_t *)(out + 4), icd->b + icd->yaml_end + 1, *(const uint32_t *)(icd->b + 4),
                                note + strlen(note), notecap - strlen(note));
        if (r < 0) { free(out); return NULL; }
    }
    if (has(what, "layout")) {
        char ln[200];
        int r = layout_records(out + 24 + y.n + 1, *(const uint32_t *)(out + 4), s, has(what, "records"), ln, sizeof ln);
        snprintf(note + strlen(note), notecap - strlen(note), "%s", ln);
        if (r < 0) { free(out); return NULL; }
    }
    return out;
}

/* ---------- substitution map ---------- */
struct mapent { char model[8]; char entry[128]; char path[1024]; };
static struct mapent *g_map; static size_t g_nmap; static int g_map_loaded;
static void load_map(void) {
    const char *p = env("NVG_AIR2NVVM_MAP"); g_map_loaded = 1;
    if (!p) return;
    FILE *f = fopen(p, "r"); if (!f) { logf_("map %s: cannot open", p); return; }
    char line[1400];
    while (fgets(line, sizeof line, f)) {
        struct mapent m;
        /* the path is the rest of the line (it may hold spaces), without its newline */
        int at = 0;
        if (line[0] == '#' || sscanf(line, "%7s %127s %n", m.model, m.entry, &at) != 2 || !at || !line[at]) continue;
        line[strcspn(line, "\r\n")] = 0;
        if (snprintf(m.path, sizeof m.path, "%s", line + at) >= (int)sizeof m.path || !m.path[0]) continue;
        g_map = realloc(g_map, (g_nmap + 1) * sizeof *g_map); g_map[g_nmap++] = m;
    }
    fclose(f);
    logf_("map %s: %zu entries", p, g_nmap);
}
/* a SPIR-V literal string (OpName, OpEntryPoint, OpString): the word-aligned, NUL-terminated name */
static int spv_has_name(const unsigned char *spv, size_t n, const char *name) {
    size_t k = strlen(name);
    for (size_t i = 0; i + k < n; i += 4)
        if (!memcmp(spv + i, name, k) && spv[i + k] == 0) return 1;
    return 0;
}
static const char *mapped(const struct shader *s, const unsigned char *spv) {
    pthread_mutex_lock(&g_lock); if (!g_map_loaded) load_map(); pthread_mutex_unlock(&g_lock);
    char m[16], h[24]; snprintf(m, sizeof m, "%u", s->model); snprintf(h, sizeof h, "fnv:%016llx", (unsigned long long)s->spv_hash);
    for (size_t i = 0; i < g_nmap; i++)
        if ((!strcmp(g_map[i].model, "*") || !strcmp(g_map[i].model, m)) &&
            (!strcmp(g_map[i].entry, "*") || !strcmp(g_map[i].entry, s->entry) || !strcmp(g_map[i].entry, h) ||
             (!strncmp(g_map[i].entry, "spv:", 4) && spv && spv_has_name(spv, s->spv_len, g_map[i].entry + 4))))
            return g_map[i].path;
    return NULL;
}

static void save_nvuc(const char *base, const char *tag, void *res) {
    const unsigned char *u = *(unsigned char **)res;
    if (!u || memcmp(u, "NVuc", 4)) { logf_("%s: no NVuc in the result", base); return; }
    uint32_t n = *(const uint32_t *)(u + 0x18);
    char p[1200]; snprintf(p, sizeof p, "%s.%s.nvuc", base, tag); write_file(p, u, n);
    logf_("saved %s (%u bytes)", p, n);
}
static void dump_words(FILE *f, const char *name, const unsigned char *p, size_t n) {
    for (size_t i = 0; i < n; i += 8) {
        uint64_t v; memcpy(&v, p + i, 8);
        if (v) fprintf(f, "%s+0x%03zx = 0x%016llx\n", name, i, (unsigned long long)v);
    }
}

static int w_compile(void *req, void *creq, void *res) {
    compile_fn real = (compile_fn)g_real_lookup("GLVCompileNVVMIRToUCode");
    sglvc_fn ser = (sglvc_fn)g_real_lookup("GLVSerializeGLVC");
    dglvc_fn des = (dglvc_fn)g_real_lookup("GLVDeserializeGLVC");
    struct shader s = t_last; t_last.valid = 0; t_last.spv = NULL; t_last.early = NULL; t_last.lowerdump = NULL; t_last.layout_mem = NULL;
    unsigned n; pthread_mutex_lock(&g_lock); n = g_seq++; pthread_mutex_unlock(&g_lock);
    const char *dir = env("NVG_AIR2NVVM_DIR");
    const char *sub = s.valid ? s.sub : NULL;
    char base[1100] = "";
    if (dir) {
        char safe[64]; size_t k = 0;
        for (const char *c = s.valid ? s.entry : "unknown"; *c && k < sizeof safe - 1; c++) safe[k++] = (*c == '/' || *c == ' ') ? '_' : *c;
        safe[k] = 0;
        snprintf(base, sizeof base, "%s/%03u-%u-%s", dir, n, s.valid ? s.model : 99u, safe);
    }
    if (!s.valid) logf_("compile #%u without a recorded lowering", n);
    else if (s.module != *(uintptr_t *)((unsigned char *)creq + 8))
        logf_("compile #%u: creq+8 %#lx is not the module lowered last (%#lx); matching by thread", n,
              (unsigned long)*(uintptr_t *)((unsigned char *)creq + 8), (unsigned long)s.module);

    /* the driver's own GLVC of this shader: the capture, and the source of the splice */
    unsigned char *icd = NULL; size_t icd_len = 0;
    if (dir || sub) {
        void *a0[4] = { req, 0, creq, (void *)host_alloc }, *a1[2] = { 0, 0 };
        ser(a0, a1);
        icd = a1[0]; icd_len = (size_t)(uintptr_t)a1[1];
        if (!icd) logf_("compile #%u: GLVSerializeGLVC gave nothing", n);
    }
    if (dir) {
        char p[1200];
        if (icd) { snprintf(p, sizeof p, "%s.icd.glvc", base); write_file(p, icd, icd_len); }
        if (s.spv) { snprintf(p, sizeof p, "%s.spv", base); write_file(p, s.spv, s.spv_len); }
        if (s.lowerdump) { snprintf(p, sizeof p, "%s.lower.txt", base); write_file(p, s.lowerdump, strlen(s.lowerdump)); }
        if (s.early) { snprintf(p, sizeof p, "%s.lower.glvc", base); write_file(p, s.early, s.early_len); }
        snprintf(p, sizeof p, "%s.state.txt", base);
        FILE *f = fopen(p, "w");
        if (f) {
            fprintf(f, "model %u\nentry %s\nspirv_bytes %zu\nspirv_fnv1a %016llx\n", s.model, s.entry, s.spv_len, (unsigned long long)s.spv_hash);
            dump_words(f, "req", req, 0x300); dump_words(f, "creq", creq, 0x200);
            fclose(f);
        }
    }
    int rc;
    if (sub) {
        size_t len = 0; unsigned char *ours = read_file(sub, &len);
        struct glvc go, gi;
        if (!ours || glvc_parse(ours, len, &go)) {
            logf_("SUBSTITUTE #%u %s: %s is not a GLVC v4 file; refusing the compile", n, s.entry, sub);
            free(ours); free(icd); return 1;
        }
        const char *what = env("NVG_AIR2NVVM_SPLICE") ? env("NVG_AIR2NVVM_SPLICE") : "dp,cgopts,opt,local,records";
        unsigned char *blob = ours; size_t blen = len; char note[256] = "nothing";
        if (strcmp(what, "none")) {
            if (!icd || glvc_parse(icd, icd_len, &gi)) {
                logf_("SUBSTITUTE #%u %s: no GLVC of the driver's own to take the layout from; refusing the compile", n, s.entry);
                free(ours); free(icd); return 1;
            }
            blob = splice_glvc(&go, &gi, &s, what, &blen, note, sizeof note);
            if (!blob) {
                logf_("SUBSTITUTE #%u %s: %s; refusing the compile", n, s.entry, note);
                free(ours); free(icd); return 1;
            }
        }
        if (dir) { char p[1200]; snprintf(p, sizeof p, "%s.air2nvvm.glvc", base); write_file(p, blob, blen); }
        unsigned char *req2 = calloc(1, 0x2000), *creq2 = calloc(1, 0x2000);
        void *spv_if = *(void **)((unsigned char *)req + 0x200);
        *(void **)req2 = *(void **)req;   /* the driver's allocator callbacks */
        void *a0[2] = { blob, (void *)(uintptr_t)blen }, *a1[2] = { req2, creq2 };
        rc = des(a0, spv_if, a1);
        if (rc) {
            logf_("SUBSTITUTE #%u %s: GLVDeserializeGLVC rc=%d; refusing the compile", n, s.entry, rc);
        } else {
            *(void **)req2 = *(void **)req;
            *(void **)(req2 + 0x200) = spv_if;
            /* air2nvvm writes the SOLID-complete dialect: compile it in mode 3 whatever the driver's own shaders use
             * (the driver lowers SPIR-V to SOLID partial, mode 1, whose compile needs request state a fresh
             * deserialized request does not have: mode 1 on a GLVC request faults inside glvkspirv) */
            uint32_t mode = env("NVG_AIR2NVVM_MODE") ? (uint32_t)strtoul(env("NVG_AIR2NVVM_MODE"), NULL, 0) : 3;
            *(uint32_t *)(req2 + 0x208) = mode;
            rc = real(req2, creq2, res);
            logf_("SUBSTITUTE #%u model=%u entry=%s glvc=%s spliced=[%s] mode=%u (driver %u) compile rc=%d", n, s.model, s.entry, sub, note,
                  mode, *(uint32_t *)((unsigned char *)req + 0x208), rc);
            if (dir && !rc) save_nvuc(base, "air2nvvm", res);
        }
        /* req2/creq2 stay alive: the result may point into what the compiler allocated for them */
        if (blob != ours) free(blob);
        free(ours);
    } else {
        rc = real(req, creq, res);
        if (dir) { logf_("compile #%u model=%u entry=%s rc=%d", n, s.model, s.entry, rc); if (!rc) save_nvuc(base, "icd", res); }
    }
    g_last_sm = *(uint32_t *)((unsigned char *)creq + 0x10);
    free(icd); free(s.spv); free(s.early); free(s.lowerdump); free(s.layout_mem);
    return rc;
}

/* ---------- the lookup ---------- */
static void *w_lookup(const char *name) {
    void *real = g_real_lookup(name);
    if (!real || !name) return real;
    if (!strcmp(name, "GLVLowerToNVVMIR")) return (void *)w_lower;
    if (!strcmp(name, "GLVCompileNVVMIRToUCode")) return (void *)w_compile;
    pthread_mutex_lock(&g_lock);
    void *r = real;
    unsigned i;
    for (i = 0; i < g_nfwd; i++) if (!strcmp(g_fwd[i].name, name)) break;
    if (i == g_nfwd && g_nfwd < NFWD) { snprintf(g_fwd[i].name, sizeof g_fwd[i].name, "%s", name); g_fwd[i].real = real; g_nfwd++; }
    if (i < g_nfwd) r = (void *)g_thunk[i];
    pthread_mutex_unlock(&g_lock);
    logf_("lookup %s", name);
    return r;
}

__attribute__((visibility("default")))
int nvg_interpose_v1(const char *module, const char *name, uintptr_t real, uintptr_t *replacement) {
    *replacement = 0;
    if (!module || !name || strncmp(module, "libnvidia-glvkspirv.so", 22) || strcmp(name, "__nvvm_p9Q27wN5qg")) return 0;
    g_real_lookup = (lookup_fn)real;
    *replacement = (uintptr_t)w_lookup;
    logf_("interposed %s %s (dir=%s map=%s splice=%s)", module, name, env("NVG_AIR2NVVM_DIR") ? env("NVG_AIR2NVVM_DIR") : "-",
          env("NVG_AIR2NVVM_MAP") ? env("NVG_AIR2NVVM_MAP") : "-", env("NVG_AIR2NVVM_SPLICE") ? env("NVG_AIR2NVVM_SPLICE") : "default");
    return 0;
}
