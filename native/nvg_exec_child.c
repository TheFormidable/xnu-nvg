/* nvg-exec-child: the child half of a guest fork that exists only to exec (fork_exec_bridge.c).
 *
 * The guest's Linux child, between fork and its exit, runs:  execvp(file, argv); write(status_fd, &errno, 4); _exit(1);
 * (libnvidia-ngx.so.620.70.06 LaunchNGXUpdater, core+0xaa840..0xaa863). xnu-nvg never forks a copy of the guest:
 * the parent posix_spawn()s this real process instead, with the guest's status pipe end as descriptor 3. It performs
 * the same exec attempt with glibc's execvp search rules on the host and, if the exec fails, reports the Linux errno
 * on descriptor 3 and exits with status 1, exactly as the guest's child would. Nothing here is guest code.
 *
 * Usage: nvg-exec-child STATUS_FD FILE      (environment: the guest's, inherited unchanged)
 * Reviewed subset: FILE is a bare name (no '/'), as the guest passes it. The parent preflights the search and only
 * spawns this child when no candidate exists, so the only exec that can succeed here is one that raced a new file
 * into PATH; argv is then {FILE}. glibc's /bin/sh fallback for ENOEXEC is not reproduced: it is reported as ENOEXEC. */
#ifdef __APPLE__
#define _DARWIN_C_SOURCE 1
#else
#define _GNU_SOURCE 1
#endif
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

extern char **environ;

/* Darwin and Linux agree on errno 1..34; the rest an exec search can return are mapped by name. */
static int linux_errno(int e) {
    if (e >= 1 && e <= 34) return e;
    switch (e) {
    case ENAMETOOLONG: return 36; case ENOSYS: return 38; case ELOOP: return 40; case ETIMEDOUT: return 110;
    case ESTALE: return 116;
#ifdef EBADARCH
    case EBADARCH: return 8;   /* a Mach-O of another architecture: Linux has only ENOEXEC */
#endif
#ifdef EBADEXEC
    case EBADEXEC: return 8;
#endif
#ifdef EBADMACHO
    case EBADMACHO: return 8;
#endif
    default: return 5;
    }
}

static _Noreturn void report(int fd, int e) {
    int le = linux_errno(e);
    ssize_t n = write(fd, &le, sizeof le);
    (void)n;
    _exit(1);
}

int main(int argc, char **argv) {
    if (argc != 3) _exit(125);
    char *end = NULL;
    long fd = strtol(argv[1], &end, 10);
    if (!*argv[1] || *end || fd < 3 || fd > 1023) _exit(125);
    const char *file = argv[2];
    size_t flen = strlen(file);
    if (!flen || strchr(file, '/')) _exit(125);
    /* The guest marked its pipe end close-on-exec (core+0xaa550): a successful exec closes it, so the parent reads EOF. */
    if (fcntl((int)fd, F_SETFD, FD_CLOEXEC) < 0) _exit(125);
    char *const xargv[2] = { (char *)file, NULL };
    /* glibc __execvpe: PATH, or confstr(_CS_PATH) "/bin:/usr/bin" when unset; an empty element is the current
     * directory; EACCES is remembered and the search goes on; ENOENT, ESTALE, ENOTDIR, ENODEV and ETIMEDOUT go on;
     * any other error ends the search with that error. */
    const char *path = getenv("PATH");
    if (!path) path = "/bin:/usr/bin";
    int got_eacces = 0, last = ENOENT;
    char buf[PATH_MAX];
    for (const char *p = path;; ) {
        const char *colon = strchr(p, ':');
        size_t dl = colon ? (size_t)(colon - p) : strlen(p);
        if (dl + 1 + flen + 1 > sizeof buf) report((int)fd, ENAMETOOLONG);   /* execve's own answer for it */
        else {
            memcpy(buf, p, dl);
            size_t at = dl;
            if (dl) buf[at++] = '/';
            memcpy(buf + at, file, flen + 1);
            execve(buf, xargv, environ);
            last = errno;
            switch (last) {
            case EACCES: got_eacces = 1; break;
            case ENOENT: case ESTALE: case ENOTDIR: case ENODEV: case ETIMEDOUT: break;
            default: report((int)fd, last);
            }
        }
        if (!colon) break;
        p = colon + 1;
    }
    report((int)fd, got_eacces ? EACCES : last);
}
