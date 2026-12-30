/* SPDX-License-Identifier: GPL-3.0-only
 *
 * NVGGL E4b-0: the OpenGL renderer bundle NVGAccelerator names in IOGLBundleName when root chooses it
 * (nvga_ctl publish nvgl). Every symbol Apple's AppleMetalOpenGLRenderer exports is forwarded to Apple's own code
 * (gen_forward.py writes the stubs), so OpenGL keeps working exactly as before, and the first NVGGL_LOG_FIRST calls of
 * each entry point are written to the unified log with their argument registers, what the pointer arguments point at
 * (as image+offset when they point into code), and for the setup entries (gen_forward.py CALL_THROUGH) the return value
 * and which words behind each pointer the call changed. That is how E4b-1 learns, on the real 24H241 GLEngine, which
 * argument of gldPopulateContextDispatch / gldUpdateDispatch is the dispatch table NVIDIA's GL will fill, and which
 * gldAttachDrawable / gldPresentFramebufferData carry the drawable. Nothing here changes what OpenGL does.
 *
 * Read it with:  log show --last 10m --style compact --predicate 'subsystem == "com.theformidable.xnu-nvg.gl"'
 * Memory behind a pointer is read with mach_vm_read_overwrite (a bad address is an error, never a fault).
 * Host test: test_nvggl.sh (Linux, ELF stubs, a fake renderer; NVGGL_RENDERER and NVGGL_LOG exist only there).
 */
#define _GNU_SOURCE   /* dladdr, process_vm_readv on the Linux host test; no effect on macOS */
#include <dlfcn.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "nvggl_names.h"
#include "nvggl_int.h"

#ifdef __APPLE__
#include <CoreFoundation/CoreFoundation.h>
#include <mach/mach.h>
#include <mach/mach_vm.h>
#include <os/log.h>
#define NVGGL_APPLE_BUNDLE "/System/Library/Extensions/AppleMetalOpenGLRenderer.bundle"
#define NVGGL_FILE_LOG_DIR "/Users/Shared/xnu-nvg/live/nvggl-log"
#include <errno.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#else
#include <sys/uio.h>
#include <unistd.h>
#endif

#define NVGGL_LOG_FIRST 16u       /* calls logged per entry point */
#define NVGGL_SNAP_BYTES 8192u    /* looked at behind each pointer argument of a call-through (975 dispatch words fit) */
#define NVGGL_DEPTH 16            /* nested call-throughs per thread */
#define NVGGL_RENDERER_MISSING 10000   /* what a stub with no Apple code returns (kCGLBadAttribute): GL then fails cleanly */

struct nvggl_regs {               /* nvggl_forward.S's frame, from rbp-192 */
    uint8_t xmm[8][16];
    uint64_t gpr[6];              /* rdi rsi rdx rcx r8 r9 */
    uint64_t rax;
    uint64_t index;
};

static void *g_target[NVGGL_COUNT];
static unsigned g_i_attach = NVGGL_COUNT, g_i_update = NVGGL_COUNT, g_i_flush = NVGGL_COUNT;
static unsigned long g_calls[NVGGL_COUNT];
static unsigned g_resolved;
static void (*g_nv_after)(const char *);   /* libnvggl_nv.dylib, in every app process (nvggl_takeover_load) */
static void (*g_nv_flush)(void);
static pthread_once_t g_once = PTHREAD_ONCE_INIT;

void nvggl_log(const char *fmt, ...)
{
    char b[960];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(b, sizeof b, fmt, ap);
    va_end(ap);
#ifdef __APPLE__
    static os_log_t log;
    if (!log)
        log = os_log_create("com.theformidable.xnu-nvg.gl", "nvggl");
    os_log(log, "%{public}s", b);
    /* a process whose os_log never reaches the log store (Firefox's GPU Helper: not one line in a whole boot) also
     * writes here when the folder exists (created by hand, removed to stop); a sandbox that forbids it loses nothing */
    static int dir = -1;
    if (dir < 0) {
        struct stat st;
        dir = !stat(NVGGL_FILE_LOG_DIR, &st) && S_ISDIR(st.st_mode);
    }
    if (dir) {
        char path[512];
        snprintf(path, sizeof path, NVGGL_FILE_LOG_DIR "/%s-%d.log", getprogname(), (int) getpid());
        /* the folder is shared: never through a link, and only into a file of this process's user */
        const int fd = open(path, O_WRONLY | O_APPEND | O_CREAT | O_NOFOLLOW | O_CLOEXEC, 0644);
        struct stat fst;
        FILE *f = NULL;
        if (fd >= 0 && !fstat(fd, &fst) && S_ISREG(fst.st_mode) && fst.st_uid == geteuid() && fst.st_nlink == 1)
            f = fdopen(fd, "a");
        if (!f && fd >= 0) close(fd);
        if (f) {
            fprintf(f, "%s\n", b);
            fclose(f);
        } else if (errno == EACCES || errno == EPERM) {
            dir = 0;   /* sandboxed process: stop retrying and flooding denial logs */
        }
    }
#else
    const char *path = getenv("NVGGL_LOG");
    FILE *f = path ? fopen(path, "a") : stderr;
    if (f) {
        fprintf(f, "%s\n", b);
        if (f != stderr)
            fclose(f);
    }
#endif
}

static int nvggl_missing(void) { return NVGGL_RENDERER_MISSING; }

static int nvggl_peek(uint64_t addr, void *buf, size_t len)
{
#ifdef __APPLE__
    mach_vm_size_t got = 0;
    return mach_vm_read_overwrite(mach_task_self(), addr, len, (mach_vm_address_t)(uintptr_t) buf, &got) == KERN_SUCCESS &&
           got == len;
#else
    struct iovec l = { buf, len }, r = { (void *)(uintptr_t) addr, len };
    return process_vm_readv(getpid(), &l, 1, &r, 1, 0) == (ssize_t) len;
#endif
}

static int nvggl_pointerish(uint64_t v) { return v >= 0x10000 && v < 0x800000000000ull; }

/* "image+0xoff" (and "<symbol>" when there is one) for an address inside a loaded image, "" otherwise */
static const char *nvggl_where(uint64_t v, char *b, size_t n)
{
    Dl_info d;
    b[0] = 0;
    if (!nvggl_pointerish(v) || !dladdr((const void *)(uintptr_t) v, &d) || !d.dli_fname)
        return b;
    const char *img = strrchr(d.dli_fname, '/');
    img = img ? img + 1 : d.dli_fname;
    if (d.dli_sname && d.dli_saddr == (void *)(uintptr_t) v)
        snprintf(b, n, "%s`%s", img, d.dli_sname);
    else
        snprintf(b, n, "%s+0x%llx", img, (unsigned long long)(v - (uint64_t)(uintptr_t) d.dli_fbase));
    return b;
}

#ifdef __APPLE__
#include <mach-o/dyld.h>
#define NVGGL_DIR "/Library/GPUBundles/Library/GPUBundles/"
/* NVIDIA's GL serves every app (Isaac 13-dic: every OpenGL app, system processes excepted; a context it cannot take
 * stays Apple's). A system process is one whose executable lives under the OS's own trees (/System/Library, /usr,
 * /bin, /sbin, /Library/Apple, /System/iOSSupport, /System/Cryptexes): WindowServer, loginwindow, the agents and daemons.
 * Apple's apps in /System/Applications (Chess) are apps. NVGGL.apps (root-owned, optional) only overrides, one line each:
 *   "-<process>"                    that process keeps Apple's GL;
 *   "<process> [present] [dylib]"   that process gets NVIDIA's GL even if it is a system one, from another dylib if
 *                                   named (a dev build, a path starting with '/'); "present" is the default and kept
 *                                   for old files. The process name may hold spaces ("Firefox GPU Helper").
 *   "*off"                          nobody gets NVIDIA's GL (the forwarders only).
 * NVGGL_APPLE=1 in a process's environment keeps that process on Apple's GL (over NVGMetal): how the fallback path
 * (G3) is measured without root. /usr/local is not the OS's: Homebrew's GL apps live there and are apps. */
static int nvggl_system_process(const char *exe)
{
    static const char *const sys[] = { "/System/Library/", "/usr/", "/bin/", "/sbin/", "/Library/Apple/",
                                       "/System/iOSSupport/", "/System/Cryptexes/", "/private/var/db/" };
    if (!strncmp(exe, "/usr/local/", 11))
        return 0;
    for (size_t i = 0; i < sizeof sys / sizeof sys[0]; i++)
        if (!strncmp(exe, sys[i], strlen(sys[i])))
            return 1;
    return 0;
}
static void nvggl_takeover_load(void)
{
    const char *me = getprogname();
    char exe[1024] = "";
    uint32_t en = sizeof exe;
    if (_NSGetExecutablePath(exe, &en))
        exe[0] = 0;
    char line[1200], dylib[1024] = NVGGL_DIR "libnvggl_nv.dylib";
    int in = exe[0] && !nvggl_system_process(exe), named = 0, present = 1;
    FILE *f = fopen(NVGGL_DIR "NVGGL.apps", "r");
    while (f && fgets(line, sizeof line, f)) {
        /* the name may hold spaces ("Firefox GPU Helper", Firefox's WebGL process): the dylib is a last word that
         * starts with '/', "present" the word before it (or the last one), the name all that comes before */
        char *w[64];
        int n = 0;
        for (char *t = strtok(line, " \t\r\n"); t && n < 64; t = strtok(NULL, " \t\r\n"))
            w[n++] = t;
        if (n < 1 || w[0][0] == '#')
            continue;
        const char *d = NULL;
        if (n >= 2 && w[n - 1][0] == '/')
            d = w[--n];
        if (n >= 2 && !strcmp(w[n - 1], "present"))
            n--;
        char name[512] = "";
        for (int i = 0; i < n; i++)
            snprintf(name + strlen(name), sizeof name - strlen(name), "%s%s", i ? " " : "", w[i]);
        if (!strcmp(name, "*off")) {
            in = 0, named = 1;
            break;
        }
        if (name[0] == '-' && !strcmp(name + 1, me)) {
            in = 0, named = 1;
            break;
        }
        if (strcmp(name, me))
            continue;
        in = named = 1;
        if (d)
            snprintf(dylib, sizeof dylib, "%s", d);
        break;
    }
    if (f)
        fclose(f);
    const char *keep = getenv("NVGGL_APPLE");
    if (in && keep && !strcmp(keep, "1"))
        in = 0, named = 2;
    if (!in) {
        if (named || !exe[0])
            nvggl_log("NVGGL %s keeps Apple's GL (%s)", me,
                      named == 2 ? "NVGGL_APPLE=1" : named ? "NVGGL.apps" : "no executable path");
        return;
    }
    void *h = dlopen(dylib, RTLD_NOW | RTLD_LOCAL);
    void (*init)(void (*)(const char *, ...), int) = h ? (void (*)(void (*)(const char *, ...), int)) dlsym(h, "nvggl_nv_init") : NULL;
    void (*after)(const char *) = h ? (void (*)(const char *)) dlsym(h, "nvggl_nv_after_update") : NULL;
    void (*flush)(void) = h ? (void (*)(void)) dlsym(h, "nvggl_nv_flush") : NULL;
    if (!init || !after || !flush) {
        nvggl_log("NVGGL FAIL takeover %s for %s: %s", dylib, me, h ? "missing entry points" : dlerror());
        return;
    }
    init(nvggl_log, present);
    g_nv_after = after, g_nv_flush = flush;
    nvggl_log("NVGGL takeover %s for %s%s", dylib, me, present ? ", present" : "");
}
#endif

static void nvggl_load(void)
{
#ifdef __APPLE__
    CFURLRef u = CFURLCreateWithFileSystemPath(kCFAllocatorDefault, CFSTR(NVGGL_APPLE_BUNDLE), kCFURLPOSIXPathStyle, true);
    static CFBundleRef apple;
    apple = u ? CFBundleCreate(kCFAllocatorDefault, u) : NULL;
    if (u)
        CFRelease(u);
    CFErrorRef err = NULL;
    if (!apple || !CFBundleLoadExecutableAndReturnError(apple, &err)) {
        nvggl_log("NVGGL FAIL load %s (%ld)", NVGGL_APPLE_BUNDLE, err ? (long) CFErrorGetCode(err) : -1L);
        if (err)
            CFRelease(err);
    } else {
        for (unsigned i = 0; i < NVGGL_COUNT; i++) {
            CFStringRef s = CFStringCreateWithCString(kCFAllocatorDefault, nvggl_names[i], kCFStringEncodingUTF8);
            g_target[i] = s ? CFBundleGetFunctionPointerForName(apple, s) : NULL;
            if (s)
                CFRelease(s);
        }
    }
#else
    const char *path = getenv("NVGGL_RENDERER");
    void *h = path ? dlopen(path, RTLD_NOW | RTLD_LOCAL) : NULL;
    if (!h)
        nvggl_log("NVGGL FAIL load %s (%s)", path ? path : "(NVGGL_RENDERER unset)", dlerror());
    for (unsigned i = 0; h && i < NVGGL_COUNT; i++)
        g_target[i] = dlsym(h, nvggl_names[i]);
#endif
    for (unsigned i = 0; i < NVGGL_COUNT; i++) {
        if (!strcmp(nvggl_names[i], "gldAttachDrawable"))
            g_i_attach = i;
        else if (!strcmp(nvggl_names[i], "gldUpdateDispatch"))
            g_i_update = i;
        else if (!strcmp(nvggl_names[i], "gldFlushContext"))
            g_i_flush = i;
        if (g_target[i])
            g_resolved++;
        else
            g_target[i] = (void *) nvggl_missing;
    }
    char me[256];
#ifdef __APPLE__
    nvggl_takeover_load();
#endif
    nvggl_log("NVGGL E4b-0 forwarder: %u/%u entry points resolved in Apple's renderer%s (pid %d, %s)", g_resolved,
              NVGGL_COUNT, g_resolved == NVGGL_COUNT ? "" : ", the rest fail", (int) getpid(),
              nvggl_where((uint64_t)(uintptr_t) nvggl_load, me, sizeof me));
}

/* mapped at all (a renderer bundle GLEngine opens but never calls still says so) */
__attribute__((constructor)) static void nvggl_mapped(void)
{
    char me[256];
    nvggl_log("NVGGL mapped in pid %d (%s)", (int) getpid(), nvggl_where((uint64_t)(uintptr_t) nvggl_mapped, me, sizeof me));
}

/* ---- one call ---- */

struct nvggl_frame {
    unsigned index, logged;
    uint8_t *snap[6];
    size_t len[6];
};
static __thread struct nvggl_frame t_stack[NVGGL_DEPTH];
static __thread int t_depth;

static void nvggl_log_args(unsigned i, unsigned long n, const struct nvggl_regs *r, const uint64_t *stack)
{
    uint64_t s[2] = { 0, 0 };
    nvggl_peek((uint64_t)(uintptr_t) stack, s, sizeof s);
    double f0;
    memcpy(&f0, r->xmm[0], sizeof f0);
    nvggl_log("#%lu %s a=[0x%llx 0x%llx 0x%llx 0x%llx 0x%llx 0x%llx] s=[0x%llx 0x%llx] al=%u f0=%g", n, nvggl_names[i],
              (unsigned long long) r->gpr[0], (unsigned long long) r->gpr[1], (unsigned long long) r->gpr[2],
              (unsigned long long) r->gpr[3], (unsigned long long) r->gpr[4], (unsigned long long) r->gpr[5],
              (unsigned long long) s[0], (unsigned long long) s[1], (unsigned)(r->rax & 0xff), f0);
    for (int a = 0; a < 6; a++) {
        uint64_t v = r->gpr[a], q[4];
        char w[200], wq[4][200];
        if (!nvggl_pointerish(v))
            continue;
        if (!nvggl_peek(v, q, sizeof q)) {
            nvggl_log("   a%d %s: unreadable", a, nvggl_where(v, w, sizeof w));
            continue;
        }
        nvggl_log("   a%d %s: 0x%llx %s | 0x%llx %s | 0x%llx %s | 0x%llx %s", a, nvggl_where(v, w, sizeof w),
                  (unsigned long long) q[0], nvggl_where(q[0], wq[0], sizeof wq[0]),
                  (unsigned long long) q[1], nvggl_where(q[1], wq[1], sizeof wq[1]),
                  (unsigned long long) q[2], nvggl_where(q[2], wq[2], sizeof wq[2]),
                  (unsigned long long) q[3], nvggl_where(q[3], wq[3], sizeof wq[3]));
    }
}

__attribute__((visibility("hidden"))) void *nvggl_spy(unsigned i, const struct nvggl_regs *r, const uint64_t *stack)
{
    pthread_once(&g_once, nvggl_load);
    if (i >= NVGGL_COUNT)
        abort();   /* the stubs and the table come from the same generator run: never */
    unsigned long n = __atomic_add_fetch(&g_calls[i], 1, __ATOMIC_RELAXED);
    int logged = n <= NVGGL_LOG_FIRST;
    if (logged)
        nvggl_log_args(i, n, r, stack);
    if (g_nv_flush && i == g_i_flush)
        g_nv_flush();
    if (nvggl_call_through[i]) {
        int d = t_depth++;
        if (d < NVGGL_DEPTH) {
            struct nvggl_frame *f = &t_stack[d];
            memset(f, 0, sizeof *f);
            f->index = i, f->logged = logged;
            for (int a = 0; logged && a < 6; a++) {
                if (!nvggl_pointerish(r->gpr[a]))
                    continue;
                for (size_t len = NVGGL_SNAP_BYTES; len >= 64; len /= 4) {   /* as much as is readable */
                    uint8_t *b = malloc(len);
                    if (b && nvggl_peek(r->gpr[a], b, len)) {
                        f->snap[a] = b, f->len[a] = len;
                        break;
                    }
                    free(b);
                }
            }
        }
    }
    return g_target[i];
}

__attribute__((visibility("hidden"))) void nvggl_spy_post(unsigned i, const struct nvggl_regs *r, uint64_t ret)
{
    int d = --t_depth;
    if (g_nv_after && (i == g_i_attach || i == g_i_update))
        g_nv_after(nvggl_names[i]);
    if (d < 0 || d >= NVGGL_DEPTH)
        return;
    struct nvggl_frame *f = &t_stack[d];
    if (f->index != i || !f->logged)
        goto out;
    char w[200];
    nvggl_log("   -> %s ret=0x%llx %s", nvggl_names[i], (unsigned long long) ret, nvggl_where(ret, w, sizeof w));
    for (int a = 0; a < 6; a++) {
        if (!f->snap[a])
            continue;
        size_t words = f->len[a] / 8, changed = 0, coded = 0;
        uint8_t *now = malloc(f->len[a]);
        if (!now || !nvggl_peek(r->gpr[a], now, f->len[a])) {
            nvggl_log("   -> a%d: unreadable after the call", a);
            free(now);
            continue;
        }
        char line[900];
        size_t used = 0;
        line[0] = 0;
        size_t first = (size_t) -1, last = 0;
        for (size_t k = 0; k < words; k++) {
            uint64_t o, v;
            memcpy(&o, f->snap[a] + 8 * k, 8);
            memcpy(&v, now + 8 * k, 8);
            if (o == v)
                continue;
            changed++;
            if (first == (size_t) -1)
                first = k;
            last = k;
            char wv[200];
            if (nvggl_where(v, wv, sizeof wv)[0])
                coded++;
            if (changed <= 6 && used < sizeof line)
                used += (size_t) snprintf(line + used, sizeof line - used, " +0x%zx=0x%llx %s", 8 * k,
                                          (unsigned long long) v, wv);
        }
        if (changed)
            nvggl_log("   -> a%d: %zu of %zu words changed (+0x%zx..+0x%zx), %zu now point into code:%s", a, changed,
                      words, 8 * first, 8 * last, coded, line);
        free(now);
    }
out:
    for (int a = 0; a < 6; a++)
        free(f->snap[a]);
    memset(f, 0, sizeof *f);
}

__attribute__((destructor)) static void nvggl_summary(void)
{
    char line[900];
    size_t used = 0;
    unsigned shown = 0;
    if (!g_resolved)
        return;   /* never loaded (no call came) or nothing to forward to: the load line said so */
    for (unsigned i = 0; i < NVGGL_COUNT; i++) {
        unsigned long n = __atomic_load_n(&g_calls[i], __ATOMIC_RELAXED);
        if (!n)
            continue;
        int k = snprintf(line + used, sizeof line - used, " %s=%lu", nvggl_names[i], n);
        if (k < 0 || used + (size_t) k >= sizeof line - 1) {
            nvggl_log("NVGGL calls:%s", line);
            used = 0;
            k = snprintf(line, sizeof line, " %s=%lu", nvggl_names[i], n);
        }
        used += (size_t) k;
        shown++;
    }
    nvggl_log("NVGGL calls:%s (%u entry points used, pid %d)", used ? line : " none", shown, (int) getpid());
}
