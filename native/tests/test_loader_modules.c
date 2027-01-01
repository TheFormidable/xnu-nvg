/* The start of the loader (inproc/nvg_loader.c): every base module's step at once, with the same images and the same refusal
 * as one by one; a module without a wrapper runs from its file only where that is safe; of an optional module only the head
 * of its manifest is read, and the one the program asked for comes with the base ones. */
#include <pthread.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#ifdef __APPLE__
#include <libproc.h>
#endif
static int threads, no_threads;
static int make_thread(pthread_t *t, const pthread_attr_t *a, void *(*f)(void *), void *p) {
    if (no_threads) return 35;
    threads++;
    return pthread_create(t, a, f, p);
}
/* what the kernel says of this process's signature, and of who can write a file: as the case needs them */
static unsigned signing; static int signing_rc; static unsigned owner; static unsigned others;
int my_csops(pid_t p, unsigned op, void *out, size_t n) { (void)p; if (op || n != 4) return -1; memcpy(out, &signing, 4); return signing_rc; }
static int my_fstat(int fd, struct stat *st) { int rc = fstat(fd, st); st->st_uid = owner; st->st_mode = (st->st_mode & ~(mode_t)022) | others; return rc; }
#define pthread_create make_thread
#define csops my_csops
#define fstat(fd, st) my_fstat(fd, st)
#include "../inproc/nvg_loader.c"
#undef pthread_create
#undef fstat
#include <assert.h>

#define N 3u
static char file[N][PATH_MAX];
static size_t size[N] = { 200, 40u << 20, 5000 };   /* the second is still being read when the others are done */

static void make(unsigned i, unsigned char fill) {
    struct module *m = &M.mod[i];
    unsigned char *e = malloc(size[i]), d[32];
    memset(m, 0, sizeof *m);
    memset(e, fill, size[i]);
    memcpy(e, "\177ELF\2\1\1", 7);
    uint64_t phoff = 64; uint16_t phnum = 1;
    memcpy(e + 32, &phoff, 8); memcpy(e + 56, &phnum, 2);
    m->id = i + 1; m->phnum = 1; memcpy(m->phdr, e + 64, 56);
    snprintf(m->name, sizeof m->name, "libm%u.so", i);
    m->span = (size[i] + 2 * PAGE) & ~(uint64_t)(PAGE - 1);
    m->nload = 1; m->load[0].va = 0; m->load[0].filesz = size[i]; m->load[0].memsz = size[i]; m->load[0].flags = 5;
    nvg_sha256(e, size[i], d);
    for (int k = 0; k < 32; k++) snprintf(m->sha + 2 * k, 3, "%02x", d[k]);
    snprintf(file[i], sizeof file[i], "%s/%s", g_dir, m->name);
    FILE *f = fopen(file[i], "wb");
    assert(f && fwrite(e, 1, size[i], f) == size[i]); fclose(f); free(e);
}
static void drop(void) {
    for (unsigned i = 0; i < N; i++) {
        struct module *m = &M.mod[i];
        if (m->base) munmap(m->base, m->span);
        wrapper_close(m); m->base = NULL;
    }
}
static void poke(unsigned i, off_t at, unsigned char c) { int fd = open(file[i], O_WRONLY); assert(fd >= 0 && pwrite(fd, &c, 1, at) == 1); close(fd); }

/* whether the page of module I that holds byte AT is its file's, or a copy of it. macOS says which file a page comes from; what is
 * written to that file later it keeps from a private mapping. Linux lets it through, in a page nobody has touched. */
static int is_files(unsigned i, off_t at) {
    unsigned char *b = M.mod[i].base;
#ifdef __APPLE__
    char path[PATH_MAX];
    return proc_regionfilename(getpid(), (uint64_t)(uintptr_t)(b + at), path, sizeof path) > 0 && strstr(path, M.mod[i].name);
#else
    int fd = open(file[i], O_RDONLY); unsigned char was; assert(fd >= 0 && pread(fd, &was, 1, at) == 1); close(fd);
    poke(i, at, was ^ 0xff);
    int seen = b[at] == (was ^ 0xff);
    assert(seen || b[at] == was);
    poke(i, at, was);
    return seen;
#endif
}
/* and the whole of module 1's image */
static int from_file(void) {
    assert(!each_module(map_module, NULL));
    int seen = is_files(1, 20 << 20);
    assert((M.mod[1].wfd >= 0) == seen);
    return seen;
}
static void test_from_file(void) {
    static const unsigned enforced[] = { 0x10, 0x100, 0x200, 0x1000, 0x2000, 0x10000 };   /* FORCED_LV, HARD, KILL, ENFORCEMENT, REQUIRE_LV, RUNTIME */
    M.mod[1].nprot = 1; M.mod[1].prot[0].size = (40u << 20) + PAGE; M.mod[1].prot[0].prot = 5;
    M.mod[1].span = (40u << 20) + 2 * PAGE;
    owner = 501; assert(!from_file()); drop();          /* a file its user can write may change after it was checked */
    owner = 0; others = 020; assert(!from_file()); drop();
    others = 002; assert(!from_file()); drop();
    others = 0;
    for (unsigned i = 0; i < sizeof enforced / sizeof *enforced; i++) { signing = enforced[i]; assert(!from_file()); drop(); }
    signing = 0; signing_rc = -1; assert(!from_file()); drop(); signing_rc = 0;
    signing = 0x3; assert(from_file());                 /* an ad hoc signature asks for nothing */
    assert(!protect_module(&M.mod[1]) && M.mod[1].wfd == -1 && M.mod[1].base[(40u << 20) - 1] == 0x22);
    assert(is_files(1, 30 << 20));                      /* and so does its code */
    drop();
}

/* A module with two relocations, one in its data and, if CODE, one in its code. */
static void test_relocated_code(int code) {
    enum { SPAN = 4 * PAGE };
    static unsigned char e[SPAN]; unsigned char d[32];
    struct module *m = &M.mod[0];
    memset(e, 0x55, sizeof e); memset(m, 0, sizeof *m);
    memcpy(e, "\177ELF\2\1\1", 7);
    uint64_t phoff = 64, dyn[][2] = { {7, 3 * PAGE + 512}, {8, code ? 48 : 24}, {9, 24}, {5, 3 * PAGE}, {10, 8}, {6, 3 * PAGE}, {0, 0} };
    uint64_t rela[2][3] = { { 2 * PAGE + 8, 8, 0x123 }, { PAGE + 16, 8, 0x456 } }; uint16_t phnum = 1;
    memcpy(e + 32, &phoff, 8); memcpy(e + 56, &phnum, 2);
    memcpy(e + 3 * PAGE + 256, dyn, sizeof dyn); memcpy(e + 3 * PAGE + 512, rela, sizeof rela);
    m->id = 1; m->phnum = 1; memcpy(m->phdr, e + 64, 56); snprintf(m->name, sizeof m->name, "libm0.so"); m->span = SPAN; m->dyn = 3 * PAGE + 256;
    m->nload = 1; m->load[0].filesz = m->load[0].memsz = SPAN;
    m->nprot = 2; m->prot[0].size = 2 * PAGE; m->prot[0].prot = 5; m->prot[1].off = 2 * PAGE; m->prot[1].size = 2 * PAGE; m->prot[1].prot = 3;
    m->count = m->relative = code ? 2 : 1;
    nvg_sha256(e, SPAN, d); for (int k = 0; k < 32; k++) snprintf(m->sha + 2 * k, 3, "%02x", d[k]);
    FILE *f = fopen(file[0], "wb"); assert(f && fwrite(e, 1, SPAN, f) == SPAN); fclose(f);
    M.nmod = 1;
    assert(!each_module(map_module, NULL) && m->wfd >= 0 && !each_module(relocate, NULL) && !each_module(protect_module, NULL));
    uint64_t v; memcpy(&v, m->base + 2 * PAGE + 8, 8); assert(v == (uintptr_t)m->base + 0x123);
    memcpy(&v, m->base + PAGE + 16, 8); assert(v == (code ? (uintptr_t)m->base + 0x456 : 0x5555555555555555u));
    if (!code) assert(is_files(0, PAGE + 100));   /* code is the file's own unless a relocation is in it */
#ifndef __APPLE__   /* which still names the file there: the page is a copy over it */
    else assert(!is_files(0, PAGE + 100));
#endif
    m->base[2 * PAGE] = 1;   /* data stays writable, and the file as it was */
    f = fopen(file[0], "rb"); fseek(f, 2 * PAGE, SEEK_SET); assert(fgetc(f) == 0x55); fclose(f);
    drop(); M.nmod = N; make(0, 0x11);
}

/* An optional module's manifest: its head at every start, the rest and its digest when it is going to be mapped. */
static void write_manifest(unsigned k, const char *tail, int good) {
    char text[2048]; unsigned char d[32];
    struct module *m = &M.mod[1];
    int n = snprintf(text, sizeof text, "NVGO 1 %s %s %u\nM %u libm1.so libwanted.so.1 %s %llu 0 0 1 0 0 0 0\nP %u ", M.driver, M.sha, OSPEC[k].id,
                     OSPEC[k].id, m->sha, (unsigned long long)m->span, OSPEC[k].id);
    for (int i = 0; i < 56; i++) n += snprintf(text + n, sizeof text - (size_t)n, "%02x", m->phdr[i]);
    n += snprintf(text + n, sizeof text - (size_t)n, "\nL %u 0 %zu 0 %zu 5\nC %u 1 0\n%s", OSPEC[k].id, size[1], size[1], OSPEC[k].id, tail);
    CC_SHA256_CTX h; CC_SHA256_Init(&h); CC_SHA256_Update(&h, text, (CC_LONG)n); CC_SHA256_Final(d, &h);
    snprintf(OS[k].manifest, sizeof OS[k].manifest, "%s/o%u", g_dir, k);
    FILE *f = fopen(OS[k].manifest, "wb"); assert(f); fwrite(text, 1, (size_t)n, f); fputs("END ", f);
    if (!good) d[0] ^= 1;
    for (int i = 0; i < 32; i++) fprintf(f, "%02x", d[i]);
    fputc('\n', f); fclose(f);
}
static void forget(unsigned k) { if (OPTM[k].base) munmap(OPTM[k].base, OPTM[k].span); wrapper_close(&OPTM[k]); free(OPTM[k].rel); free(OPTM[k].exp); memset(&OPTM[k], 0, sizeof OPTM[k]); OS[k].state = OS[k].read = 0; OS[k].error[0] = OS[k].sha[0] = 0; }
static void test_optional(void) {
    for (unsigned k = 0; k < NOPT; k++) snprintf(OS[k].manifest, sizeof OS[k].manifest, "%s/none", g_dir);
    snprintf(M.driver, sizeof M.driver, "0"); memset(M.sha, 'a', 64);
    write_manifest(0, "", 1); write_manifest(3, "what is this\n", 1);
    optional_heads();
    assert(OS[0].state == 1 && !strcmp(OPTM[0].soname, "libwanted.so.1") && OPTM[0].span == M.mod[1].span && !OPTM[0].nload && !OS[0].read);
    assert(OS[3].state == 1 && OS[1].state == 0 && !g_error[0]);   /* what follows the head is not looked at yet */
    assert(!optional_read(0) && OPTM[0].nload == 1 && OPTM[0].count == 1 && strlen(OS[0].sha) == 64 && !optional_read(0));
    assert(optional_read(3) && strstr(g_error, "manifest line 6 refused") && optional_read(3)); g_error[0] = 0;
    forget(0); forget(3);

    write_manifest(0, "", 0); optional_heads(); assert(OS[0].state == 1 && optional_read(0) && strstr(g_error, "digest")); g_error[0] = 0; forget(0);
    M.sha[0] = 'b'; write_manifest(0, "", 1); M.sha[0] = 'a';   /* made for another base: refused from the start, as before */
    optional_heads(); assert(OS[0].state == 3 && strstr(OS[0].error, "manifest line 1 refused") && !g_error[0]); forget(0);

    write_manifest(0, "", 1); optional_heads();
    g_want = "libother.so"; assert(!wanted()); g_want = NULL; assert(!wanted());
    g_want = "libwanted.so.1"; assert(wanted() == &OPTM[0]);
    threads = 0; assert(!each_module(map_module, wanted()) && threads == N);
    assert(OS[0].read && OPTM[0].base && !memcmp(OPTM[0].base, M.mod[1].base, size[1])); drop(); forget(0);

    write_manifest(0, "", 0); optional_heads();                /* one that cannot be used is its own business: the base loads */
    assert(!each_module(map_module, wanted()) && !g_error[0] && M.mod[1].base && !OPTM[0].base && OS[0].state == 1); drop(); forget(0);
    char beyond[80]; snprintf(beyond, sizeof beyond, "L %u 0 4096 %zu 4096 5\n", OSPEC[0].id, size[1]);
    write_manifest(0, beyond, 1); optional_heads();            /* nor does one that fails half mapped stay so: optional_load() would take it for mapped */
    assert(!each_module(map_module, wanted()) && !g_error[0] && OS[0].read && OPTM[0].nload == 2 && !OPTM[0].base && OPTM[0].wfd == -1);
    assert(map_module(&OPTM[0]) && strstr(g_error, "load outside file")); g_error[0] = 0; drop(); forget(0);
    for (unsigned k = 0; k < 4; k += 3) { char p[PATH_MAX]; snprintf(p, sizeof p, "%s/o%u", g_dir, k); unlink(p); }
}

/* answers 0 only when the N modules are in it at the same time */
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER; static pthread_cond_t cv = PTHREAD_COND_INITIALIZER; static unsigned inside;
static int meet(struct module *m) {
    struct timespec until; clock_gettime(CLOCK_REALTIME, &until); until.tv_sec += 20;
    int rc = 0;
    pthread_mutex_lock(&mu); inside++; pthread_cond_broadcast(&cv);
    while (inside < N && !rc) rc = pthread_cond_timedwait(&cv, &mu, &until);
    pthread_mutex_unlock(&mu);
    if (rc) REFUSE("%s alone", m->name);
    return 0;
}
static unsigned order[N], done;
static int in_order(struct module *m) { order[done++] = m->id; return 0; }

int main(void) {
    snprintf(g_dir, sizeof g_dir, "/tmp/nvg-loader-XXXXXX");
    assert(mkdtemp(g_dir));
    M.nmod = N;
    for (unsigned i = 0; i < N; i++) make(i, (unsigned char)(0x11 * (i + 1)));

    assert(!each_module(map_module, NULL) && !g_error[0] && threads == N - 1);
    for (unsigned i = 0; i < N; i++) {
        struct module *m = &M.mod[i];
        assert(m->base && !memcmp(m->base, "\177ELF", 4) && m->base[size[i] - 1] == 0x11 * (i + 1) && !m->base[size[i]]);
    }
    drop();

    assert(!each_module(meet, NULL) && "the modules take their step at once");

    M.mod[1].sha[0] ^= 1; M.mod[2].sha[0] ^= 1;   /* two refusals: the last one is ready long before the other */
    assert(each_module(map_module, NULL) == -1 && strstr(g_error, "libm1.so: SHA-256"));
    assert(M.mod[0].base && !M.mod[1].base && !M.mod[2].base);
    drop(); M.mod[1].sha[0] ^= 1; M.mod[2].sha[0] ^= 1;

    set_error("%s", "said by this thread"); assert(!strcmp(nvg_inproc_error(), "said by this thread"));
    g_error[0] = 0; no_threads = 1; threads = 0;   /* a process that gets no more threads loads all the same */
    assert(!each_module(in_order, NULL) && done == N && order[0] == 1 && order[1] == 2 && order[2] == 3);
    assert(!each_module(map_module, NULL) && !threads && M.mod[0].base && M.mod[1].base && M.mod[2].base);
    M.mod[1].sha[0] ^= 1; drop();
    assert(each_module(map_module, NULL) == -1 && strstr(g_error, "libm1.so: SHA-256"));
    drop();

    M.mod[1].sha[0] ^= 1; no_threads = 0; g_error[0] = 0;

    test_from_file();
    test_relocated_code(0); test_relocated_code(1);
    test_optional();

    for (unsigned i = 0; i < N; i++) unlink(file[i]);
    rmdir(g_dir);
    puts("PASS test_loader_modules");
    return 0;
}
