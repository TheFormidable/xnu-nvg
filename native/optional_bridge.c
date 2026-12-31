/* Stage 146: ABI adapters needed only by the optional libcuda.so.1 module.
 *
 * The proprietary Vulkan driver dlopen()s libcuda.so.1 for acceleration
 * structures, ray queries and VK_NVX_binary_import. libcuda imports 41
 * glibc symbols that the reviewed five-module closure never needed. Each one
 * is either implemented with Linux semantics on top of Darwin, or refused with
 * a real Linux error (ENOSYS 38 for a facility this ABI does not provide,
 * EOPNOTSUPP 95 for an unsupported mode). A refusal is never reported as
 * success, and the first refusal of each name prints one NVG_OPTIONAL_REFUSED
 * line so a run shows exactly which facility the driver reached for.
 * Two calls have no error channel at all (__assert_fail, getopt_long): they
 * print and terminate the way glibc's assert does, never guess a result.
 *
 * These symbols are bound only by the optional manifest (inproc_manifest.py
 * --optional); the base closure's relocations and providers are unchanged. */
#ifdef __APPLE__
#define _DARWIN_C_SOURCE 1
#else
#define _GNU_SOURCE 1
#endif
#include <sys/resource.h>
#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <pthread.h>
#include <signal.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>
#ifdef __APPLE__
#include <libproc.h>
#include <mach/mach.h>
#include <sys/sysctl.h>
#endif
#include "guest_fd.h"
#include "nvg_note.h"
#undef fprintf   /* nvg_note_fprintf is for our own notes: what the guest itself says (perror, warnx) goes where it says */

int *nvg_errno_location(void);
_Noreturn void nvg_worker_abort(void);
void *nvg_realloc(void *, size_t);
int nvg_getc(FILE *);
int nvg_ferror(FILE *);

static int fail(int e) { *nvg_errno_location() = e; return -1; }
static int host_err(int e) {
    switch (e) {
    case EPERM: return 1; case ENOENT: return 2; case EINTR: return 4; case EIO: return 5;
    case EBADF: return 9; case EAGAIN: return 11; case ENOMEM: return 12; case EACCES: return 13;
    case EFAULT: return 14; case EBUSY: return 16; case EEXIST: return 17; case EINVAL: return 22;
    case ENOSPC: return 28; case EROFS: return 30; case ENAMETOOLONG: return 36; case ENOSYS: return 38;
    case ENOTSUP: return 95; default: return 5;
    }
}

/* ---------- one line per refused facility ---------- */
enum { R_TIMERFD_CREATE, R_TIMERFD_SETTIME, R_SHM_OPEN, R_SHM_UNLINK, R_MREMAP, R_NFTW,
       R_EXECLE, R_EXECVP, R_PTHREAD_KILL, R_DLMOPEN, R_SETENV, R_UNSETENV,
       R_FORK, R_SHMGET, R_SHMAT, R_SHMDT, R_SIGACTION, R_RAISE, R_TCGETATTR, R_TCSETATTR, R_GETADDRINFO,
       R_GETNAMEINFO, R_GETHOSTBYNAME, R_GETPEERNAME, R_GETSOCKNAME, R_SENDTO, R_RECVFROM,
       R_VFORK, R_IOPL, R_SETMNTENT, R_SCHED_SETAFFINITY, R_PTHREAD_SETAFFINITY, R_SCHED_GETCPU, R_FDOPENDIR,
       R_SHMCTL, R_SETPRIORITY, R_UTIMES, R_SYSTEM,
       R_FREOPEN, R_SYSVSIGNAL, R_UNLINKAT, R_FCHMODAT, R_UTIMENSAT, R_STATVFS, R_SENDFILE, R_FSTATFS, R_COUNT };
_Static_assert(R_COUNT <= 64, "refused_mask is 64 bits");
static const char *const refused_name[R_COUNT] = {
    "timerfd_create", "timerfd_settime", "shm_open", "shm_unlink", "mremap", "nftw",
    "execle", "execvp", "pthread_kill", "dlmopen", "setenv", "unsetenv",
    "fork", "shmget", "shmat", "shmdt", "sigaction", "raise", "tcgetattr", "tcsetattr", "getaddrinfo",
    "getnameinfo", "gethostbyname", "getpeername", "getsockname", "sendto", "recvfrom",
    "vfork", "iopl", "setmntent", "sched_setaffinity", "pthread_setaffinity_np", "sched_getcpu", "fdopendir",
    "shmctl", "setpriority", "utimes", "system", "freopen", "__sysv_signal", "unlinkat", "fchmodat", "utimensat", "statvfs", "sendfile", "fstatfs" };
static atomic_ulong refused_mask;
static atomic_ulong refused_calls[R_COUNT];
static void note_once(unsigned id, const char *what, const char *detail) {
    atomic_fetch_add(&refused_calls[id], 1);
    unsigned long bit = 1ul << id;
    if (atomic_fetch_or(&refused_mask, bit) & bit) return;
    int saved = errno;
    nvg_note_fprintf(stderr, "NVG_OPTIONAL_%s %s%s%s\n", what, refused_name[id], detail ? " " : "", detail ? detail : "");
    fflush(stderr); errno = saved;
}
static int refuse(unsigned id, int linux_errno) { note_once(id, "REFUSED", NULL); return fail(linux_errno); }
/* Diagnostics for the facade's identity: how often each refused facility was reached. */
int nvg_optional_refusals(char *out, size_t cap) {
    size_t n = 0;
    for (unsigned i = 0; i < R_COUNT; i++) {
        unsigned long c = atomic_load(&refused_calls[i]);
        if (!c) continue;
        int k = snprintf(out + n, n < cap ? cap - n : 0, "%s\"%s\":%lu", n ? "," : "", refused_name[i], c);
        if (k > 0) n += (size_t)k;
    }
    if (cap) out[n < cap ? n : cap - 1] = 0;
    return (int)n;
}

/* ---------- no error channel: print and terminate like glibc ---------- */
static void last_words(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void last_words(const char *fmt, ...) {
    char t[512]; va_list ap; va_start(ap, fmt); vsnprintf(t, sizeof t, fmt, ap); va_end(ap);
    fprintf(stderr, "%s\n", t); fflush(stderr);
#ifdef __APPLE__
    nvg_log("NVGMetal facade %s", t);
#endif
}
_Noreturn void nvg___assert_fail(const char *assertion, const char *file, unsigned line, const char *function) {
    last_words("NVG_GUEST_ASSERT %s:%u: %s: Assertion `%s' failed.", file ? file : "?", line, function ? function : "?", assertion ? assertion : "?");
    nvg_worker_abort();
}
/* getopt_long parses a process command line; the in-process facade has none to give the guest
 * (the Metal application's argv is not the driver's). Any answer would be invented. */
char *nvg_optarg;
int nvg_optind = 1;
_Noreturn int nvg_getopt_long(int argc, char *const argv[], const char *optstring, const void *longopts, int *longindex) {
    (void)argc; (void)argv; (void)optstring; (void)longopts; (void)longindex;
    last_words("NVG_OPTIONAL_FATAL getopt_long has no guest command line in the in-process facade");
    nvg_worker_abort();
}

/* ---------- stdio ---------- */
/* glibc __getdelim on a host FILE, growing the caller's buffer with the guest allocator. */
int64_t nvg___getdelim(char **line, size_t *size, int delim, FILE *f) {
    if (!line || !size || !f) return fail(22);
    if (!*line) *size = 0;
    size_t used = 0;
    for (;;) {
        int c = nvg_getc(f);
        if (c == EOF) {
            if (used == 0 || nvg_ferror(f)) return -1;   /* errno left as the stream set it */
            break;
        }
        if (used + 2 > *size) {
            size_t want = *size ? *size * 2 : 120;
            if (want < used + 2 || want > (size_t)INT64_MAX) return fail(75);
            char *p = nvg_realloc(*line, want);
            if (!p) return fail(12);
            *line = p; *size = want;
        }
        (*line)[used++] = (char)c;
        if (c == (unsigned char)delim) break;
    }
    if (used + 1 > *size) {
        char *p = nvg_realloc(*line, used + 1);
        if (!p) return fail(12);
        *line = p; *size = used + 1;
    }
    (*line)[used] = 0;
    return (int64_t)used;
}

/* ---------- process / fork ---------- */
int nvg_optional_execle(const char *path, const char *arg, ...) { (void)path; (void)arg; return refuse(R_EXECLE, 38); }
int nvg_optional_execvp(const char *file, char *const argv[]) { (void)file; (void)argv; return refuse(R_EXECVP, 38); }

/* Linux setenv/unsetenv change the process environment; in process that is the host's. */
int nvg_setenv(const char *name, const char *value, int overwrite) {
    if (!name || !*name || strchr(name, '=') || !value) return fail(22);
    note_once(R_SETENV, "ENV", name);
    int saved = errno, rc = setenv(name, value, overwrite), e = errno; errno = saved;
    return rc ? fail(host_err(e)) : 0;
}
int nvg_unsetenv(const char *name) {
    if (!name || !*name || strchr(name, '=')) return fail(22);
    note_once(R_UNSETENV, "ENV", name);
    int saved = errno, rc = unsetenv(name), e = errno; errno = saved;
    return rc ? fail(host_err(e)) : 0;
}

/* ---------- descriptors ---------- */
int nvg_guest_dup3(int oldfd, int newfd, int flags) {
    if (oldfd == newfd || (flags & ~0x80000)) return fail(22);   /* only O_CLOEXEC */
    int rc = nvg_guest_dup2(oldfd, newfd);
    if (rc < 0 || !(flags & 0x80000)) return rc;
    if (nvg_guest_setfd(rc, 1) < 0) { int e = *nvg_errno_location(); nvg_guest_close(rc); return fail(e); }
    return rc;
}
int nvg_guest_fchmod(int fd, unsigned mode) {
    int host = nvg_guest_pin_native(fd);
    if (host < 0) return -1;
    int saved = errno, rc = fchmod(host, (mode_t)(mode & 07777u)), e = errno;
    close(host); errno = saved;
    return rc ? fail(host_err(e)) : 0;
}
/* libnvoptix (its on-disk cache): fsync and fchown on the host descriptor behind the guest's. */
int nvg_guest_fsync(int fd) {
    int host = nvg_guest_pin_native(fd);
    if (host < 0) return -1;
    int saved = errno, rc = fsync(host), e = errno;
    close(host); errno = saved;
    return rc ? fail(host_err(e)) : 0;
}
int nvg_guest_fchown(int fd, unsigned owner, unsigned group) {
    int host = nvg_guest_pin_native(fd);
    if (host < 0) return -1;
    int saved = errno, rc = fchown(host, (uid_t)owner, (gid_t)group), e = errno;
    close(host); errno = saved;
    return rc ? fail(host_err(e)) : 0;
}
/* Linux eventfd(2): a real counter in the guest descriptor table (guest_fd.c EVENT). */
int nvg_optional_eventfd(unsigned initval, int flags) { return nvg_guest_eventfd(initval, flags); }
int nvg_optional_timerfd_create(int clockid, int flags) { return nvg_guest_timerfd_create(clockid, flags); }
int nvg_optional_timerfd_settime(int fd, int flags, const void *nv, void *old) { return nvg_guest_timerfd_settime(fd, flags, nv, old); }
int nvg_optional_shm_open(const char *name, int oflag, unsigned mode) { return nvg_guest_shm_open(name, oflag, mode); }
int nvg_optional_shm_unlink(const char *name) { return nvg_guest_shm_unlink(name); }
int nvg_optional_nftw(const char *dir, void *fn, int fds, int flags) { (void)dir; (void)fn; (void)fds; (void)flags; return refuse(R_NFTW, 38); }

/* ---------- memory ---------- */
void *nvg_optional_mremap(void *old, size_t oldsize, size_t newsize, int flags, ...) {
    (void)old; (void)oldsize; (void)newsize; (void)flags;
    refuse(R_MREMAP, 38); return (void *)-1;   /* MAP_FAILED */
}
int nvg_msync(void *addr, size_t len, int flags) {
    /* Linux MS_ASYNC 1, MS_INVALIDATE 2, MS_SYNC 4; exactly one of ASYNC/SYNC may be set. */
    if ((flags & ~7) || ((flags & 1) && (flags & 4)) || ((uintptr_t)addr & 4095)) return fail(22);
    int native = (flags & 1 ? MS_ASYNC : 0) | (flags & 2 ? MS_INVALIDATE : 0) | (flags & 4 ? MS_SYNC : 0);
    int saved = errno, rc = msync(addr, len, native), e = errno; errno = saved;
    return rc ? fail(e == ENOMEM ? 12 : host_err(e)) : 0;
}

/* ---------- math ---------- */
long nvg_lround(double x) { int saved = errno; long r = lround(x); errno = saved; return r; }

/* ---------- threads ---------- */
/* glibc pthread_spinlock_t is a 4-byte int; 0 unlocked. Process-shared needs no extra state. */
int nvg_pthread_spin_init(void *lock, int pshared) {
    if (!lock || (pshared != 0 && pshared != 1)) return 22;
    atomic_store_explicit((_Atomic int *)lock, 0, memory_order_release); return 0;
}
int nvg_pthread_spin_destroy(void *lock) { return lock ? 0 : 22; }
int nvg_pthread_spin_lock(void *lock) {
    if (!lock) return 22;
    _Atomic int *l = lock;
    for (unsigned spins = 0;; spins++) {
        if (!atomic_exchange_explicit(l, 1, memory_order_acquire)) return 0;
        while (atomic_load_explicit(l, memory_order_relaxed)) { if (++spins % 1024 == 0) sched_yield(); else __builtin_ia32_pause(); }
    }
}
int nvg_pthread_spin_trylock(void *lock) {
    if (!lock) return 22;
    return atomic_exchange_explicit((_Atomic int *)lock, 1, memory_order_acquire) ? 16 : 0;
}
int nvg_pthread_spin_unlock(void *lock) {
    if (!lock) return 22;
    atomic_store_explicit((_Atomic int *)lock, 0, memory_order_release); return 0;
}
/* glibc pthread_rwlockattr_t: { int lockkind; int pshared; } = 8 bytes; default all zero.
 * nvg_pthread_rwlock_init accepts exactly that default (pthread_bridge.c). */
int nvg_pthread_rwlockattr_init(void *a) { if (!a) return 22; memset(a, 0, 8); return 0; }
int nvg_pthread_rwlockattr_destroy(void *a) { return a ? 0 : 22; }
int nvg_pthread_rwlockattr_setpshared(void *a, int pshared) {
    if (!a || (pshared != 0 && pshared != 1)) return 22;
    return pshared ? 95 : 0;
}
int nvg_pthread_kill(uint64_t thread, int sig) {
    if (!thread) return 3;
    if (sig < 0 || sig > 64) return 22;
    if (sig != 0) { note_once(R_PTHREAD_KILL, "REFUSED", NULL); return 95; }   /* no guest signal delivery */
    pthread_t t; memcpy(&t, &thread, sizeof t);
    int rc = pthread_kill(t, 0);
    return rc == ESRCH ? 3 : rc ? 22 : 0;
}

/* ---------- dynamic linking ---------- */
void nvg_link_set_error(const char *);
void *nvg_dlmopen(long lmid, const char *name, int flags) {
    (void)lmid; (void)name; (void)flags;
    note_once(R_DLMOPEN, "REFUSED", name);
    nvg_link_set_error("dlmopen: link-map namespaces are not provided");
    return NULL;
}

/* ---------- sysinfo ---------- */
struct nvg_sysinfo {
    int64_t uptime; uint64_t loads[3]; uint64_t totalram, freeram, sharedram, bufferram, totalswap, freeswap;
    uint16_t procs, pad; uint32_t pad2; uint64_t totalhigh, freehigh; uint32_t mem_unit; char f[4];
};
_Static_assert(sizeof(struct nvg_sysinfo) == 112, "Linux x86-64 struct sysinfo");
int nvg_sysinfo(struct nvg_sysinfo *out) {
    if (!out) return fail(14);
#ifdef __APPLE__
    struct nvg_sysinfo s; memset(&s, 0, sizeof s);
    struct timeval boot; size_t n = sizeof boot; int mib[2] = { CTL_KERN, KERN_BOOTTIME };
    if (sysctl(mib, 2, &boot, &n, NULL, 0)) return fail(5);
    s.uptime = (int64_t)(time(NULL) - boot.tv_sec);
    double l[3];
    if (getloadavg(l, 3) != 3) return fail(5);
    for (int i = 0; i < 3; i++) s.loads[i] = (uint64_t)(l[i] * 65536.0);
    uint64_t mem; n = sizeof mem;
    if (sysctlbyname("hw.memsize", &mem, &n, NULL, 0)) return fail(5);
    s.totalram = mem;
    vm_statistics64_data_t vm; mach_msg_type_number_t cnt = HOST_VM_INFO64_COUNT;
    mach_port_t host = mach_host_self();
    kern_return_t kr = host_statistics64(host, HOST_VM_INFO64, (host_info64_t)&vm, &cnt);
    mach_port_deallocate(mach_task_self(), host);
    if (kr != KERN_SUCCESS) return fail(5);
    s.freeram = (uint64_t)vm.free_count * (uint64_t)vm_kernel_page_size;
    /* Darwin has no Linux shared/buffer accounting: those stay 0, as Linux reports for an absent pool. */
    struct xsw_usage sw; n = sizeof sw;
    if (!sysctlbyname("vm.swapusage", &sw, &n, NULL, 0)) { s.totalswap = sw.xsu_total; s.freeswap = sw.xsu_avail; }
    int np = proc_listallpids(NULL, 0);
    s.procs = (uint16_t)(np > 0 ? (np > 65535 ? 65535 : np) : 0);
    s.mem_unit = 1;
    memcpy(out, &s, sizeof s);
    return 0;
#else
    (void)out; return fail(38);
#endif
}

/* ---------- Stage 149: NGX core (module 35) and DLSS snippet (module 36) ----------
 * Facilities an in-process graphics runtime does not provide: refused with ENOSYS (38), never
 * pretended. NGX reaches the network only for its optional over-the-air snippet updates; the
 * facade gives it none (no name resolution, no datagrams). It installs no signal handlers in
 * the host application, forks nothing, and has no SysV shared memory or terminal. */
/* fork itself is fork_exec_bridge.c: one reviewed fork-for-exec site gets a real child; every other fork lands here. */
int nvg_optional_fork_refused(void) { return refuse(R_FORK, 38); }
int nvg_optional_shmget(int key, size_t size, int flags) { (void)key; (void)size; (void)flags; return refuse(R_SHMGET, 38); }
void *nvg_optional_shmat(int id, const void *addr, int flags) { (void)id; (void)addr; (void)flags; refuse(R_SHMAT, 38); return (void *)-1; }
int nvg_optional_shmdt(const void *addr) { (void)addr; return refuse(R_SHMDT, 38); }
int nvg_optional_shmctl(int id, int cmd, void *buf) { (void)id; (void)cmd; (void)buf; return refuse(R_SHMCTL, 38); }
/* libnvoptix: thread priority and file times of its cache; neither is offered to the guest. */
int nvg_optional_setpriority(int which, unsigned who, int prio) { (void)which; (void)who; (void)prio; return refuse(R_SETPRIORITY, 38); }
/* libnvcuvid / libnvidia-encode read the process's nice value before raising their threads'. PRIO_PROCESS (0) of the
 * caller is the only question Darwin can answer the same way (a Linux thread id names nothing here): the host's. */
int nvg_optional_getpriority(int which, unsigned who) {
    if (which != 0 || (who && who != (unsigned)getpid())) return fail(3);   /* ESRCH */
    const int saved = errno; errno = 0;
    const int v = getpriority(PRIO_PROCESS, 0);
    if (v == -1 && errno) { errno = saved; return fail(1); }
    errno = saved; return v;
}
/* NVRTC (libnvrtc.so.12, the CUDA toolkit's run-time compiler). system(): no shell is offered to the guest; with a
 * null command it answers "no command processor" (0), as C allows. perror and ctime are the host's with the guest's
 * errno and a thread's own buffer. */
char *nvg_strerror(int);
int nvg_optional_system(const char *cmd) { if (!cmd) return 0; return refuse(R_SYSTEM, 38); }
void nvg_optional_perror(const char *s) {
    const int e = *nvg_errno_location();
    if (s && *s) fprintf(stderr, "%s: %s\n", s, nvg_strerror(e)); else fprintf(stderr, "%s\n", nvg_strerror(e));
}
char *nvg_optional_ctime(const int64_t *t) {
    static _Thread_local char buf[32];
    if (!t) return NULL;
    time_t v = (time_t)*t; return ctime_r(&v, buf);
}
int nvg_optional_utimes(const char *path, const void *times) { (void)path; (void)times; return refuse(R_UTIMES, 38); }
/* cuSOLVER and libstdc++ (std::filesystem): not offered to the guest, refused with ENOSYS. __sysv_signal answers SIG_ERR. */
void *nvg_optional_freopen(const char *p, const char *m, void *f) { (void)p; (void)m; (void)f; refuse(R_FREOPEN, 38); return NULL; }
void *nvg_optional___sysv_signal(int sig, void *handler) { (void)sig; (void)handler; refuse(R_SYSVSIGNAL, 38); return (void *)-1; }
int nvg_optional_unlinkat(int d, const char *p, int flags) { (void)d; (void)p; (void)flags; return refuse(R_UNLINKAT, 38); }
int nvg_optional_fchmodat(int d, const char *p, unsigned mode, int flags) { (void)d; (void)p; (void)mode; (void)flags; return refuse(R_FCHMODAT, 38); }
int nvg_optional_utimensat(int d, const char *p, const void *times, int flags) { (void)d; (void)p; (void)times; (void)flags; return refuse(R_UTIMENSAT, 38); }
int nvg_optional_statvfs(const char *p, void *out) { (void)p; (void)out; return refuse(R_STATVFS, 38); }
long nvg_optional_sendfile(int out, int in, void *off, size_t n) { (void)out; (void)in; (void)off; (void)n; return refuse(R_SENDFILE, 38); }
int nvg_optional_sigaction(int sig, const void *act, void *old) { (void)act; (void)old; char d[16]; snprintf(d, sizeof d, "sig=%d", sig);
    note_once(R_SIGACTION, "REFUSED", d); return fail(38); }
int nvg_optional_raise(int sig) { char d[16]; snprintf(d, sizeof d, "sig=%d", sig); note_once(R_RAISE, "REFUSED", d); return fail(38); }
int nvg_optional_tcgetattr(int fd, void *t) { (void)fd; (void)t; return refuse(R_TCGETATTR, 38); }
int nvg_optional_tcsetattr(int fd, int act, const void *t) { (void)fd; (void)act; (void)t; return refuse(R_TCSETATTR, 38); }
/* glibc EAI_SYSTEM (-11) with errno ENOSYS: "System error", the real reason, not a made-up lookup failure */
int nvg_optional_getaddrinfo(const char *node, const char *service, const void *hints, void **res) {
    (void)service; (void)hints; if (res) *res = NULL;
    note_once(R_GETADDRINFO, "REFUSED", node ? node : "(null)"); fail(38); return -11;
}
int nvg_optional_getnameinfo(const void *sa, unsigned len, char *host, unsigned hl, char *serv, unsigned sl, int flags) {
    (void)sa; (void)len; (void)host; (void)hl; (void)serv; (void)sl; (void)flags; refuse(R_GETNAMEINFO, 38); return -11;
}
void *nvg_optional_gethostbyname(const char *name) { note_once(R_GETHOSTBYNAME, "REFUSED", name ? name : "(null)"); return NULL; }
/* getaddrinfo never returns a list here, so the only list freeaddrinfo can see is NULL */
void nvg_optional_freeaddrinfo(void *res) {
    if (!res) return;
    last_words("NVG_OPTIONAL_FATAL freeaddrinfo of a list the facade never produced");
    nvg_worker_abort();
}
const char *nvg_optional_gai_strerror(int code) {
    switch (code) {   /* glibc's own texts */
    case -1: return "Bad value for ai_flags"; case -2: return "Name or service not known";
    case -3: return "Temporary failure in name resolution"; case -4: return "Non-recoverable failure in name resolution";
    case -6: return "ai_family not supported"; case -7: return "ai_socktype not supported";
    case -8: return "Servname not supported for ai_socktype"; case -10: return "Memory allocation failure";
    case -11: return "System error"; case -12: return "Argument buffer overflow";
    default: return "Unknown error";
    }
}
int nvg_optional_getpeername(int fd, void *sa, unsigned *len) { (void)fd; (void)sa; (void)len; return refuse(R_GETPEERNAME, 38); }
int nvg_optional_getsockname(int fd, void *sa, unsigned *len) { (void)fd; (void)sa; (void)len; return refuse(R_GETSOCKNAME, 38); }
long nvg_optional_sendto(int fd, const void *b, size_t n, int fl, const void *sa, unsigned len) {
    (void)fd; (void)b; (void)n; (void)fl; (void)sa; (void)len; return refuse(R_SENDTO, 38);
}
long nvg_optional_recvfrom(int fd, void *b, size_t n, int fl, void *sa, unsigned *len) {
    (void)fd; (void)b; (void)n; (void)fl; (void)sa; (void)len; return refuse(R_RECVFROM, 38);
}
/* getentropy: real kernel randomness; glibc refuses more than 256 bytes with EIO */
#ifdef __APPLE__
#include <sys/random.h>
#endif
int nvg_getentropy(void *buf, size_t n) {
    if (n > 256) return fail(5);
    if (!n) return 0;
    int saved = errno, rc = getentropy(buf, n), e = errno; errno = saved;
    return rc ? fail(e == EFAULT ? 14 : 5) : 0;
}

/* ---------- CUPTI (module 82) ---------- */
int nvg_posix_memalign(void **, size_t, size_t);
int nvg_guest_fsync(int);
void *nvg_aligned_alloc(size_t align, size_t n) {
    void *p = NULL; if (!align || (align & (align - 1))) { fail(22); return NULL; }
    int rc = nvg_posix_memalign(&p, align < sizeof(void *) ? sizeof(void *) : align, n);
    if (rc) { fail(rc == EINVAL ? 22 : 12); return NULL; }
    return p;
}
char *nvg_basename(const char *p) { const char *s = strrchr(p, '/'); return (char *)(s ? s + 1 : p); }   /* GNU basename */
int nvg_fdatasync(int fd) { return nvg_guest_fsync(fd); }
int nvg_posix_fadvise(int fd, int64_t off, int64_t len, int advice) { (void)fd; (void)off; (void)len; return advice < 0 || advice > 5 ? 22 : 0; }
long nvg_getrandom(void *buf, size_t n, unsigned flags) {
    if (flags & ~7u) return fail(22);
    if (n > 0x1ffffff) n = 0x1ffffff;
    for (size_t at = 0; at < n; at += 256)
        if (nvg_getentropy((char *)buf + at, n - at > 256 ? 256 : n - at)) return -1;
    return (long)n;
}
int nvg_getpwuid_r(uint32_t, void *, char *, size_t, void **);
void *nvg_getpwuid(uint32_t uid) {   /* the non-reentrant form over the reentrant bridge; glibc struct passwd is 48 bytes */
    static _Thread_local uint64_t pw[6]; static _Thread_local char text[4096]; void *found = NULL;
    int rc = nvg_getpwuid_r(uid, pw, text, sizeof text, &found); if (rc) fail(rc);
    return found;
}
int nvg_getpwnam_r(const char *, void *, char *, size_t, void **);
void *nvg_getpwnam(const char *name) {   /* NVVM; as nvg_getpwuid, over the reentrant bridge */
    static _Thread_local uint64_t pw[6]; static _Thread_local char text[4096]; void *found = NULL;
    int rc = nvg_getpwnam_r(name, pw, text, sizeof text, &found); if (rc) fail(rc);
    return found;
}
int nvg_getsid(int pid) {
    int saved = errno; pid_t r = getsid(pid); int e = errno; errno = saved;
    return r < 0 ? fail(host_err(e)) : (int)r;
}
char *nvg_asctime(const struct tm *t) {   /* glibc's struct tm has the host's layout on x86_64 */
    _Static_assert(sizeof(struct tm) == 56, "struct tm");
    int saved = errno; char *r = asctime(t); errno = saved;
    if (!r) fail(75);   /* EOVERFLOW */
    return r;
}
size_t nvg_wcstombs(char *d, const wchar_t *s, size_t n) {
    int saved = errno; size_t r = wcstombs(d, s, n); errno = saved;
    if (r == (size_t)-1) fail(84);
    return r;
}
int nvg_optional_fstatfs(int fd, void *out) { (void)fd; (void)out; return refuse(R_FSTATFS, 38); }

/* ---------- Stage 149: NVIDIA NVML (optional module 37) ----------
 * Architecture/export metadata is audited only for 620.70.06; 620.85.02 deliberately compiles with
 * NVG_NVML_UNVERIFIED_TABLES and returns NOT_SUPPORTED for those table-dependent answers.
 * NGX needs only nvmlInit, the device count/handle, the architecture and MC_GET_ARCH_INFO through the
 * export table; the rest of NVML's surface (hwloc topology, persistence daemon, /proc/mounts, port I/O)
 * is refused honestly or implemented exactly. */
#include <arpa/inet.h>
#include <stdarg.h>
void *nvg_malloc(size_t);
void nvg_free(void *);
int nvg_nanosleep(const void *, void *);
double nvg_strtod(const char *, char **);
int nvg_guest_pin_native(int);
int nvg_vsnprintf(char *, size_t, const char *, va_list);
int nvg_optional_vfork(void) { return refuse(R_VFORK, 38); }
int nvg_optional_iopl(int level) { (void)level; return refuse(R_IOPL, 38); }
int nvg_optional_sched_setaffinity(int pid, size_t n, const void *set) { (void)pid; (void)n; (void)set; return refuse(R_SCHED_SETAFFINITY, 38); }
/* pthread_*: the error number is the return value. Darwin has no thread-to-CPU binding to offer. */
int nvg_optional_pthread_setaffinity_np(uint64_t t, size_t n, const void *set) { (void)t; (void)n; (void)set; note_once(R_PTHREAD_SETAFFINITY, "REFUSED", NULL); return 38; }
int nvg_optional_sched_getcpu(void) { return refuse(R_SCHED_GETCPU, 38); }
/* the guest has no mount table; getmntent_r/endmntent can only see the NULL setmntent returned */
void *nvg_optional_setmntent(const char *file, const char *mode) { (void)mode; note_once(R_SETMNTENT, "REFUSED", file ? file : "(null)"); fail(38); return NULL; }
void *nvg_optional_getmntent_r(void *fp, void *m, char *buf, int n) { (void)fp; (void)m; (void)buf; (void)n; return NULL; }
int nvg_optional_endmntent(void *fp) { (void)fp; return 1; }
void *nvg_optional_fdopendir(int fd) { (void)fd; refuse(R_FDOPENDIR, 38); return NULL; }
/* libnvfatbin: C locale only (as the gettext bridges), stdio buffering on the host FILE the guest holds */
char *nvg_optional_setlocale(int category, const char *locale) {
    (void)category;
    static char c_name[] = "C";
    return !locale || !*locale || !strcmp(locale, "C") || !strcmp(locale, "POSIX") ? c_name : NULL;
}
char *nvg_optional_bindtextdomain(const char *domain, const char *dir) {
    static char dflt[] = "/usr/share/locale";
    if (!domain || !*domain) { fail(22); return NULL; }
    return dir ? (char *)(uintptr_t)dir : dflt;   /* no catalogue is ever loaded */
}
int nvg_optional_setvbuf(FILE *f, char *buf, int mode, size_t size) {
    if (!f || mode < 0 || mode > 2) { fail(22); return -1; }   /* _IOFBF 0, _IOLBF 1, _IONBF 2 on both systems */
    return setvbuf(f, buf, mode, size);
}
/* cuBLAS: tzset (the host's zone database), the fortified realpath and C++ thread_local destructors */
void nvg_optional_tzset(void) { tzset(); }
char *nvg_realpath(const char *, char *);
char *nvg___realpath_chk(const char *path, char *resolved, size_t len) {
    if (len < 4096) {   /* glibc: __chk_fail when the buffer is smaller than Linux PATH_MAX */
        last_words("NVG_GUEST_FATAL *** buffer overflow detected ***: terminated");
        nvg_worker_abort();
    }
    return nvg_realpath(path, resolved);
}
/* __cxa_thread_atexit_impl(dtor, obj, dso): run dtor(obj) when the calling thread ends, last registered first.
 * Those of the thread that calls exit() run at process exit, as glibc's exit() does. */
struct tl_dtor { void (*fn)(void *); void *obj; struct tl_dtor *next; };
static pthread_key_t tl_key; static pthread_once_t tl_once = PTHREAD_ONCE_INIT; static int tl_ok;
static void tl_run(void *head) {
    struct tl_dtor *d = head;
    while (d) {
        struct tl_dtor *n = d->next; void (*fn)(void *) = d->fn; void *obj = d->obj;
        pthread_setspecific(tl_key, n);   /* a destructor may register another */
        free(d); fn(obj);
        d = pthread_getspecific(tl_key);
    }
    pthread_setspecific(tl_key, NULL);
}
static void tl_exit(void) { if (tl_ok) tl_run(pthread_getspecific(tl_key)); }   /* the thread that calls exit() */
static void tl_init(void) { tl_ok = !pthread_key_create(&tl_key, tl_run); if (tl_ok) atexit(tl_exit); }
int nvg___cxa_thread_atexit_impl(void (*fn)(void *), void *obj, void *dso) {
    (void)dso;
    pthread_once(&tl_once, tl_init);
    struct tl_dtor *d = tl_ok && fn ? malloc(sizeof *d) : NULL;
    if (!d) return -1;
    d->fn = fn; d->obj = obj; d->next = pthread_getspecific(tl_key);
    if (pthread_setspecific(tl_key, d)) { free(d); return -1; }
    return 0;
}
_Noreturn void nvg___stack_chk_fail(void) {
    last_words("NVG_GUEST_FATAL *** stack smashing detected ***: terminated");
    nvg_worker_abort();
}
/* glibc CPU_ALLOC: one unsigned long per 64 CPUs, from the guest allocator */
void *nvg___sched_cpualloc(size_t count) {
    if (count > SIZE_MAX - 63) { fail(12); return NULL; }
    return nvg_malloc((count + 63) / 64 * sizeof(unsigned long));
}
void nvg___sched_cpufree(void *set) { nvg_free(set); }
char *nvg___strtok_r(char *s, const char *delim, char **save) { return strtok_r(s, delim, save); }
double nvg_atof(const char *s) { return nvg_strtod(s, NULL); }
uint32_t nvg_htonl(uint32_t v) { return htonl(v); }
uint32_t nvg_ntohl(uint32_t v) { return ntohl(v); }
float nvg_modff(float v, float *ip) { return modff(v, ip); }
unsigned nvg_sleep(unsigned seconds) {
    struct { int64_t s, ns; } req = { seconds, 0 }, rem = { 0, 0 };
    if (!nvg_nanosleep(&req, &rem)) return 0;
    return (unsigned)(rem.s + (rem.ns > 0));
}
/* pread/pwrite on a guest descriptor through a native pin (an RM descriptor has none: EBADF/ESPIPE) */
long nvg_pread(int fd, void *b, size_t n, int64_t off) {
    int pin = nvg_guest_pin_native(fd); if (pin < 0) return -1;
    int saved = errno; ssize_t rc = pread(pin, b, n, (off_t)off); int e = errno; (void)close(pin); errno = saved;
    return rc < 0 ? fail(e == ESPIPE ? 29 : e == EINVAL ? 22 : host_err(e)) : rc;
}
long nvg_pwrite(int fd, const void *b, size_t n, int64_t off) {
    int pin = nvg_guest_pin_native(fd); if (pin < 0) return -1;
    int saved = errno; ssize_t rc = pwrite(pin, b, n, (off_t)off); int e = errno; (void)close(pin); errno = saved;
    return rc < 0 ? fail(e == ESPIPE ? 29 : e == EINVAL ? 22 : host_err(e)) : rc;
}
/* asprintf: the result is rendered by the checked vsnprintf bridge into guest-allocated storage */
int nvg_asprintf(char **out, const char *fmt, ...) {
    if (!out || !fmt) return fail(22);
    va_list ap, aq; va_start(ap, fmt); va_copy(aq, ap);
    int n = nvg_vsnprintf(NULL, 0, fmt, ap); va_end(ap);
    if (n < 0) { va_end(aq); return -1; }
    char *p = nvg_malloc((size_t)n + 1);
    if (!p) { va_end(aq); return -1; }
    int m = nvg_vsnprintf(p, (size_t)n + 1, fmt, aq); va_end(aq);
    if (m != n) { nvg_free(p); return fail(5); }
    *out = p; return n;
}
/* syslog has no error channel: the message is one of our notes, tagged, never one of the host program's own */
void nvg_syslog(int pri, const char *fmt, ...) {
    char msg[512]; va_list ap; va_start(ap, fmt);
    int saved = errno; int n = fmt ? nvg_vsnprintf(msg, sizeof msg, fmt, ap) : -1; va_end(ap);
    nvg_note_fprintf(stderr, "NVG_GUEST_SYSLOG pri=%d %s\n", pri, n >= 0 ? msg : (fmt ? fmt : "(null)"));
    fflush(stderr); errno = saved;
}
void nvg_warnx(const char *fmt, ...) {
    char msg[512]; va_list ap; va_start(ap, fmt);
    int saved = errno; int n = fmt ? nvg_vsnprintf(msg, sizeof msg, fmt, ap) : 0; va_end(ap);
#ifdef __APPLE__
    const char *prog = getprogname();
#else
    const char *prog = program_invocation_short_name;   /* the Linux host-test build */
#endif
    fprintf(stderr, "%s: %s\n", prog, n >= 0 ? (fmt ? msg : "") : fmt);
    fflush(stderr); errno = saved;
}
/* glibc program_invocation_name: the process's argv[0], set before any guest code runs */
#ifdef __APPLE__
#include <crt_externs.h>
#endif
char *nvg_program_invocation_name = "";
__attribute__((constructor)) static void invocation_name_init(void) {
#ifdef __APPLE__
    char ***argv = _NSGetArgv();
    if (argv && *argv && (*argv)[0]) nvg_program_invocation_name = (*argv)[0];
#endif
}
/* pthread_getaffinity_np: Darwin binds no thread to a CPU subset, so the true mask is every online
 * CPU (what Linux reports for an unrestricted thread). EINVAL if the caller's set cannot hold it. */
int nvg_optional_pthread_getaffinity_np(uint64_t t, size_t n, unsigned char *set) {
    (void)t;
    int cpus = 0; size_t len = sizeof cpus;
    int saved = errno;
#ifdef __APPLE__
    if (sysctlbyname("hw.logicalcpu_max", &cpus, &len, NULL, 0) || cpus <= 0) { errno = saved; return 5; }
#else
    (void)len; long conf = sysconf(_SC_NPROCESSORS_CONF);   /* the Linux host-test build */
    if (conf <= 0 || conf > 1 << 16) { errno = saved; return 5; }
    cpus = (int)conf;
#endif
    errno = saved;
    if (!set || n * 8 < (size_t)cpus) return 22;
    memset(set, 0, n);
    for (int i = 0; i < cpus; i++) set[i / 8] |= (unsigned char)(1u << (i % 8));
    return 0;
}
