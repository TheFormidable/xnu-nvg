/* Stage 149: a guest fork that exists only to exec, served with a real child process (native/ngx/known-issues.md §1).
 *
 * libnvidia-ngx.so.620.70.06 LaunchNGXUpdater (core+0xaa450) runs, on every NVSDK_NGX_*_Init:
 *   pipe(p)                      core+0xaa51b   p at the caller's [rsp+8], [rsp+0xc]
 *   fcntl(p[1], F_GETFD/F_SETFD | FD_CLOEXEC)   core+0xaa533, 0xaa550
 *   pid = fork()                 core+0xaa55d   (returns to core+0xaa562)
 *   child:  close(p[0]); argv = split("nvidia-ngx-updater" + cmdline); execvp("nvidia-ngx-updater", argv);
 *           write(p[1], &errno, 4); _exit(1)
 *   parent: close(p[1]); read(p[0], &e, 4) retried on EINTR/EAGAIN; close(p[0]);
 *           e != 0: "child failed to exec nvidia-ngx-updater, errno=%d", 0xBAD00002; e == 0 (EOF): launched, 1.
 *           No waitpid: the child is left for the process to reap, as on Linux.
 *   fork < 0: "failed to fork process", 0xBAD00002 WITHOUT closing p: two descriptors lost per Init.
 *
 * The guest's child runs only guest bookkeeping (argv strings) before execvp, and libcuda's two atfork child
 * handlers (libcuda+0x2c5b30, +0x3532b0), which reset libcuda's private state; all of it dies with the exec or _exit.
 * So this bridge never copies the guest: for exactly that call site of exactly that file (SHA-256), it posix_spawn()s
 * nvg-exec-child (nvg_exec_child.c), a real process that performs the same execvp search and, on failure, writes the
 * Linux errno to the pipe and exits 1. The guest parent gets a real PID and walks its normal path, which closes both
 * ends of the pipe. prepare/parent atfork handlers run in the parent around the spawn, as glibc's fork runs them.
 *
 * Reviewed subset, otherwise the fork is refused exactly as before (nvg_optional_fork_refused, ENOSYS):
 *  - the return address is the reviewed site in a module armed by the loader with its verified SHA-256;
 *  - the two descriptors at the site's frame offset are live host pipe ends (read end O_RDONLY, write end O_WRONLY
 *    and guest close-on-exec, as the guest set it);
 *  - no candidate for the file exists on the search path (glibc rules): the exec can only fail, so the argv the guest
 *    would have built cannot matter. A Linux ELF updater could not run on the host anyway.
 *  - nvg-exec-child is a regular executable next to the library that holds this bridge.
 * Every other guest fork, from any other address, is refused exactly as before. */
#ifdef __APPLE__
#define _DARWIN_C_SOURCE 1
#else
#define _GNU_SOURCE 1
#endif
#include "guest_fd.h"
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <pthread.h>
#include <spawn.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "nvg_note.h"   /* its refusals, in the system's log; its lines on stderr, only when asked for */
#ifdef __APPLE__
#include <crt_externs.h>   /* a dylib has no environ symbol of its own */
#define HOST_ENVIRON (*_NSGetEnviron())
#else
extern char **environ;
#define HOST_ENVIRON environ
#endif

int *nvg_errno_location(void);
int nvg_optional_fork_refused(void);
void nvg_atfork_run_parent_side(int);

static const struct site {
    const char *sha256, *name, *file;
    uintptr_t fork_return;   /* module offset of the instruction after the call to fork */
    unsigned pipe_slot;      /* caller's rsp at the call + this = int pipefd[2] */
} SITES[] = {
    { "68ac7184bfc27f6b6fef1080a2054ae9919ef8c825421b4722d517c789e88942", "LaunchNGXUpdater", "nvidia-ngx-updater",
      0xaa562, 8 },
};
#define NSITES (sizeof SITES / sizeof SITES[0])
static uintptr_t armed[NSITES];
static unsigned long spawned[NSITES];
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;

/* Called by the loader once a module is mapped from a file whose SHA-256 it verified. Returns the number of sites
 * armed in it (0 for a module without one), or -22. */
int nvg_fork_exec_module(const char *sha256, uintptr_t base, size_t span) {
    if (!sha256 || !base || !span) return -22;
    int n = 0;
    pthread_mutex_lock(&lock);
    for (unsigned i = 0; i < NSITES; i++)
        if (!strcmp(sha256, SITES[i].sha256) && SITES[i].fork_return < span) { armed[i] = base; n++; }
    pthread_mutex_unlock(&lock);
    return n;
}
/* Diagnostics: children spawned for the site armed in a module, by site name. */
unsigned long nvg_fork_exec_count(const char *name) {
    unsigned long n = 0;
    pthread_mutex_lock(&lock);
    for (unsigned i = 0; i < NSITES; i++) if (name && !strcmp(name, SITES[i].name)) n += spawned[i];
    pthread_mutex_unlock(&lock);
    return n;
}

static void say(const char *fmt, ...) {
    int saved = errno; char line[1024]; va_list ap; va_start(ap, fmt);
    vsnprintf(line, sizeof line, fmt, ap); va_end(ap);
    fprintf(stderr, "%s\n", line); fflush(stderr);
    errno = saved;
}

/* glibc execvp's search: does any candidate for a bare file name exist? *found gets the first one. */
static int candidate_exists(const char *file, char *found, size_t cap) {
    const char *path = getenv("PATH");
    if (!path) path = "/bin:/usr/bin";   /* glibc confstr(_CS_PATH) */
    size_t flen = strlen(file);
    for (const char *p = path;; ) {
        const char *colon = strchr(p, ':');
        size_t dl = colon ? (size_t)(colon - p) : strlen(p);
        if (dl + 1 + flen + 1 <= cap) {
            memcpy(found, p, dl);
            size_t at = dl;
            if (dl) found[at++] = '/';
            memcpy(found + at, file, flen + 1);
            struct stat st;
            if (!stat(found, &st)) return 1;
        }
        if (!colon) break;
        p = colon + 1;
    }
    found[0] = 0;
    return 0;
}

static int helper_path(char *out, size_t cap) {
    Dl_info di;
    char real[PATH_MAX];
    if (!dladdr((void *)(uintptr_t)nvg_fork_exec_module, &di) || !di.dli_fname) return -1;
    const char *src = di.dli_fname;
#ifdef __linux__
    char exe[PATH_MAX];
    if (!strchr(src, '/')) {   /* glibc names the main program by its argv[0] */
        ssize_t n = readlink("/proc/self/exe", exe, sizeof exe - 1);
        if (n <= 0) return -1;
        exe[n] = 0; src = exe;
    }
#endif
    if (!realpath(src, real)) return -1;
    char *slash = strrchr(real, '/');
    if (!slash) return -1;
    *slash = 0;
    if (snprintf(out, cap, "%s/nvg-exec-child", real) >= (int)cap) return -1;
    struct stat st;
    if (stat(out, &st) || !S_ISREG(st.st_mode) || access(out, X_OK)) return -1;
    return 0;
}

static int pipe_end(int fd, int want_mode) {
    int pin = nvg_guest_pin_native(fd);
    if (pin < 0) return -1;
    struct stat st;
    int fl = fcntl(pin, F_GETFL);
    if (fstat(pin, &st) || !S_ISFIFO(st.st_mode) || fl < 0 || (fl & O_ACCMODE) != want_mode) { close(pin); return -1; }
    return pin;
}

/* >0: the PID of the real child; 0: not this bridge's call (the caller refuses as before). */
static int site_fork(uintptr_t ret, const unsigned char *caller_sp) {
    int guest_errno = *nvg_errno_location(), saved = errno;
    pthread_mutex_lock(&lock);   /* serializes these spawns; held across them */
    int idx = -1;
    for (unsigned i = 0; i < NSITES; i++) if (armed[i] && armed[i] + SITES[i].fork_return == ret) idx = (int)i;
    if (idx < 0) { pthread_mutex_unlock(&lock); return 0; }
    const struct site *s = &SITES[idx];
    int fds[2];
    memcpy(fds, caller_sp + s->pipe_slot, sizeof fds);
    const char *why = NULL;
    char found[PATH_MAX] = "", helper[PATH_MAX];
    int rpin = -1, wpin = -1, pid = 0, spawn_error = 0;
    if (fds[0] == fds[1] || nvg_guest_getfd(fds[0]) < 0) why = "read end is not a live guest descriptor";
    else if (nvg_guest_getfd(fds[1]) != 1) why = "write end is not a live close-on-exec guest descriptor";
    else if ((rpin = pipe_end(fds[0], O_RDONLY)) < 0) why = "read end is not a host pipe read end";
    else if ((wpin = pipe_end(fds[1], O_WRONLY)) < 0) why = "write end is not a host pipe write end";
    else if (candidate_exists(s->file, found, sizeof found)) why = "a candidate exists on the search path";
    else if (helper_path(helper, sizeof helper)) why = "nvg-exec-child is not next to the ABI runtime";
    if (!why) {
        posix_spawn_file_actions_t fa;
        posix_spawnattr_t at;
        int e = posix_spawn_file_actions_init(&fa);
        if (!e) {
            e = posix_spawnattr_init(&at);
            if (!e) {
#ifdef __APPLE__
                e = posix_spawnattr_setflags(&at, POSIX_SPAWN_CLOEXEC_DEFAULT);
                for (int i = 0; !e && i < 3; i++) if (fcntl(i, F_GETFD) >= 0) e = posix_spawn_file_actions_addinherit_np(&fa, i);
                if (!e) e = posix_spawn_file_actions_adddup2(&fa, wpin, 3);
#elif defined(__GLIBC__) && (__GLIBC__ > 2 || __GLIBC_MINOR__ >= 34)
                e = posix_spawn_file_actions_adddup2(&fa, wpin, 3);
                if (!e) e = posix_spawn_file_actions_addclosefrom_np(&fa, 4);
#else
                e = ENOTSUP;   /* no close-all action: never leak the host's descriptors into the child */
#endif
                if (!e) {
                    char *argv[4] = { "nvg-exec-child", "3", (char *)s->file, NULL };
                    pid_t child = 0;
                    nvg_atfork_run_parent_side(0);
                    e = posix_spawn(&child, helper, &fa, &at, argv, HOST_ENVIRON);
                    nvg_atfork_run_parent_side(1);
                    if (!e) pid = (int)child;
                }
                posix_spawnattr_destroy(&at);
            }
            posix_spawn_file_actions_destroy(&fa);
        }
        if (!pid) { why = "posix_spawn of nvg-exec-child failed"; spawn_error = e; }
    }
    if (rpin >= 0) close(rpin);
    if (wpin >= 0) close(wpin);
    if (pid > 0) {
        spawned[idx]++;
        say("NVG_FORK_EXEC site=%s pid=%d pipe=%d/%d file=%s helper=%s", s->name, pid, fds[0], fds[1], s->file, helper);
    } else {
        say("NVG_FORK_EXEC_REFUSED site=%s reason=%s%s%s spawn_error=%d", s->name, why, found[0] ? " path=" : "", found, spawn_error);
    }
    pthread_mutex_unlock(&lock);
    *nvg_errno_location() = guest_errno; errno = saved;
    return pid;
}

/* libc.so.6 fork (optional modules). The guest reaches it through its PLT, so the return address is the guest's
 * and the caller's stack pointer at the call is just above it. The frame address is only trusted when the saved
 * return address in it is the one the compiler reports. */
__attribute__((noinline)) int nvg_optional_fork(void) {
    void *ra = __builtin_return_address(0);
    void *const *frame = __builtin_frame_address(0);
    if (frame && frame[1] == ra) {
        int pid = site_fork((uintptr_t)ra, (const unsigned char *)(frame + 2));
        if (pid > 0) return pid;
    }
    return nvg_optional_fork_refused();
}
