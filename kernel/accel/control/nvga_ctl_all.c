/* SPDX-License-Identifier: GPL-3.0-only
 *
 * nvga_ctl all (P9, 2508c38b:docs/historico/diseno/NVGA-A4-superficies.md §9.5): every NVGA check of a K1 boot, one after another, each in its own
 * process (this same binary run again with the stage's subcommand), with one verdict per stage and one for the run.
 *
 *   nvga_ctl all [--only s1,s2,...] [--skip s1,...] [--ce MiB[,MiB...]] [--frames N] [--idle S] [--max S] [--log DIR]
 *
 * Stages, in this order: publish, surf, hold, cpulock, ce (one per MiB in --ce, default 40,256), flip (--frames, default
 * 240). publish, surf, hold and cpulock need NVGAccelerator (nvga=1 nvgaccel=1); ce needs NVGAControl and root; flip
 * needs root and NVGFramebuffer driving the display (it takes the screen for a few seconds, so it goes last).
 *
 * A stage's verdict:
 *   PASS     the subcommand exited 0 (each subcommand prints PASS/FAIL per step and exits 0 only when every step passed).
 *   FAIL     it exited nonzero.
 *   SKIP     not run: it needs root and this run is not root, or an earlier stage stopped the run.
 *   TIMEOUT  no output for --idle seconds (default 60) or longer than --max seconds (default 300) in all: SIGINT, then
 *            SIGKILL 5 s later. A process that does not go after SIGKILL is stuck in the kernel: reported, and the run
 *            ends there without waiting for it.
 *   CRASH    it ended by a signal (a BAR1 read that faulted, an abort).
 * Stop conditions: after every stage the run reads the unified log for "NVRM: Xid" lines since it began (not log's own
 * record of the query), and WindowServer's pid (from the short BSD info, readable without root). A new Xid, a WindowServer that is gone or restarted, a TIMEOUT or a CRASH stops the run: every later stage is
 * SKIP. A plain FAIL does not stop it (the next stage's checks are independent).
 * Exit status: 0 every selected stage PASS; 1 any FAIL, TIMEOUT, CRASH or stop; 3 no failure but some stage skipped
 * (for example, without sudo); 2 usage. With --log DIR each stage's whole output also goes to DIR/<n>-<stage>.txt and
 * the summary to DIR/resumen.txt.
 *
 * Nothing here talks to the GPU or the kernel: the stages do, through their own subcommands. The host test
 * (host/ctl/run_ctl_host.sh) builds this file against fakes of the five platform hooks below.
 */
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <spawn.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

int nvga_ctl_all(int argc, char **argv);

/* ---- platform hooks: the Mac's own answers; the host test supplies its fakes (host/ctl/fake_mac.c) ---- */
#ifdef __APPLE__
#include <libproc.h>
#include <mach-o/dyld.h>
extern char **environ;

static int all_self_path(char *buf, size_t len)
{
    uint32_t n = (uint32_t) len;
    char raw[4096];
    uint32_t rn = sizeof raw;
    if (_NSGetExecutablePath(raw, &rn) != 0)
        return -1;
    if (!realpath(raw, buf)) {
        if (strlen(raw) >= n)
            return -1;
        strcpy(buf, raw);
    }
    return 0;
}

static int all_is_root(void) { return geteuid() == 0; }

/* WindowServer's pid, 0 when it is not running */
static int all_ws_pid(void)
{
    int n = proc_listallpids(NULL, 0);
    if (n <= 0)
        return 0;
    pid_t *pids = calloc((size_t) n + 64, sizeof *pids);
    if (!pids)
        return 0;
    n = proc_listallpids(pids, (int) (((size_t) n + 64) * sizeof *pids));
    int found = 0;
    for (int i = 0; i < n && !found; i++) {
        /* proc_name() answers EPERM for another user's process without root (WindowServer is _windowserver's);
         * the short BSD info is readable by anyone and carries the command name */
        struct proc_bsdshortinfo bi;
        if (pids[i] > 0 && proc_pidinfo(pids[i], PROC_PIDT_SHORTBSDINFO, 0, &bi, sizeof bi) == (int) sizeof bi &&
            !strncmp(bi.pbsi_comm, "WindowServer", sizeof bi.pbsi_comm))
            found = pids[i];
    }
    free(pids);
    return found;
}

/* "Xid" lines of the unified log since `since` (the RM prints "NVRM: Xid ..." itself, kernel/xnu/src/nvxnu_log.c);
 * -1 when the log could not be read. Read with /usr/bin/log, as the K1 sequences do. */
static int all_xid_count(time_t since)
{
    char start[32];
    struct tm tm;
    localtime_r(&since, &tm);
    strftime(start, sizeof start, "%Y-%m-%d %H:%M:%S", &tm);
    /* "NVRM: Xid" is how the RM starts the line. /usr/bin/log logs its own invocation (args and all), so a looser
     * predicate counts every earlier `log show` as an Xid: its own lines are left out by process and by text. */
    char *args[] = { "log", "show", "--style", "compact", "--start", start, "--predicate",
                     "eventMessage CONTAINS \"NVRM: Xid\" AND process != \"log\"", NULL };
    int fd[2];
    if (pipe(fd))
        return -1;
    posix_spawn_file_actions_t fa;
    posix_spawn_file_actions_init(&fa);
    posix_spawn_file_actions_adddup2(&fa, fd[1], 1);
    posix_spawn_file_actions_addclose(&fa, fd[0]);
    posix_spawn_file_actions_addopen(&fa, 2, "/dev/null", O_WRONLY, 0);
    pid_t pid;
    int e = posix_spawn(&pid, "/usr/bin/log", &fa, NULL, args, environ);
    posix_spawn_file_actions_destroy(&fa);
    close(fd[1]);
    if (e) {
        close(fd[0]);
        return -1;
    }
    FILE *f = fdopen(fd[0], "r");
    int count = 0;
    char line[2048];
    while (f && fgets(line, sizeof line, f))
        if (strstr(line, "NVRM: Xid") && !strstr(line, "Filtering the log data") && !strstr(line, "eventMessage CONTAINS"))
            count++;
    if (f)
        fclose(f);
    else
        close(fd[0]);
    int st = 0;
    waitpid(pid, &st, 0);
    return WIFEXITED(st) && WEXITSTATUS(st) == 0 ? count : -1;
}
#else
extern char **environ;
int nvga_fake_self_path(char *buf, size_t len);
int nvga_fake_is_root(void);
int nvga_fake_ws_pid(void);
int nvga_fake_xid_count(time_t since);
static int all_self_path(char *buf, size_t len) { return nvga_fake_self_path(buf, len); }
static int all_is_root(void) { return nvga_fake_is_root(); }
static int all_ws_pid(void) { return nvga_fake_ws_pid(); }
static int all_xid_count(time_t since) { return nvga_fake_xid_count(since); }
#endif

/* ---- the stages ---- */

enum { ST_PASS, ST_FAIL, ST_SKIP, ST_TIMEOUT, ST_CRASH, ST_STUCK };
static const char *const verdict_name[] = { "PASS", "FAIL", "SKIP", "TIMEOUT", "CRASH", "TIMEOUT" };

#define ALL_MAX_STAGES 12
struct stage {
    char name[16];     /* the subcommand */
    char arg[24];      /* its argument, or "" */
    int root;          /* needs root */
    int verdict, code; /* code: exit status, or the signal */
    double secs;
    char why[256];
};

static double now_s(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double) t.tv_sec + (double) t.tv_nsec / 1e9;
}

static int listed(const char *list, const char *name)
{
    if (!list)
        return 0;
    size_t n = strlen(name);
    for (const char *p = list; *p;) {
        const char *e = strchr(p, ',');
        size_t len = e ? (size_t) (e - p) : strlen(p);
        if (len == n && !strncmp(p, name, n))
            return 1;
        if (!e)
            break;
        p = e + 1;
    }
    return 0;
}

static int known(const char *list)
{
    static const char *const names[] = { "publish", "surf", "hold", "cpulock", "ce", "flip" };
    if (!list)
        return 1;
    for (const char *p = list; *p;) {
        const char *e = strchr(p, ',');
        size_t len = e ? (size_t) (e - p) : strlen(p);
        int ok = 0;
        for (unsigned i = 0; i < sizeof names / sizeof names[0]; i++)
            ok |= strlen(names[i]) == len && !strncmp(p, names[i], len);
        if (!ok)
            return 0;
        if (!e)
            break;
        p = e + 1;
    }
    return 1;
}

static void out2(FILE *log, const char *buf, size_t n)
{
    fwrite(buf, 1, n, stdout);
    fflush(stdout);
    if (log) {
        fwrite(buf, 1, n, log);
        fflush(log);
    }
}

static void say(FILE *log, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static void say(FILE *log, const char *fmt, ...)
{
    char buf[1024];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    if (n > 0)
        out2(log, buf, (size_t) n < sizeof buf ? (size_t) n : sizeof buf - 1);
}

/* Run one stage as a child of this binary; its stdout and stderr through a pipe to ours (and to `log`). */
static void run_stage(const char *self, struct stage *s, int idle, int max, FILE *log)
{
    char *args[4] = { "nvga_ctl", s->name, s->arg[0] ? s->arg : NULL, NULL };
    int fd[2];
    if (pipe(fd)) {
        s->verdict = ST_FAIL, s->code = errno;
        snprintf(s->why, sizeof s->why, "pipe: %s", strerror(errno));
        return;
    }
    posix_spawn_file_actions_t fa;
    posix_spawn_file_actions_init(&fa);
    posix_spawn_file_actions_adddup2(&fa, fd[1], 1);
    posix_spawn_file_actions_adddup2(&fa, fd[1], 2);
    posix_spawn_file_actions_addclose(&fa, fd[0]);
    pid_t pid;
    fflush(stdout);
    const double t0 = now_s();
    int e = posix_spawn(&pid, self, &fa, NULL, args, environ);
    posix_spawn_file_actions_destroy(&fa);
    close(fd[1]);
    if (e) {
        close(fd[0]);
        s->verdict = ST_FAIL, s->code = e;
        snprintf(s->why, sizeof s->why, "no se pudo lanzar el propio nvga_ctl: %s", strerror(e));
        return;
    }
    double last = t0, killed_at = 0;
    int sent = 0, open_ = 1, status = 0, done = 0;
    while (!done) {
        if (open_) {
            struct pollfd p = { fd[0], POLLIN, 0 };
            int r = poll(&p, 1, 200);
            if (r > 0) {
                char buf[4096];
                ssize_t n = read(fd[0], buf, sizeof buf);
                if (n > 0) {
                    out2(log, buf, (size_t) n);
                    last = now_s();
                } else if (n == 0 || (errno != EINTR && errno != EAGAIN)) {
                    open_ = 0;
                }
            }
        } else {
            usleep(200 * 1000);
        }
        pid_t w = waitpid(pid, &status, WNOHANG);
        if (w == pid) {
            done = 1;
            break;
        }
        const double t = now_s();
        if (!sent && (t - last >= idle || t - t0 >= max)) {
            snprintf(s->why, sizeof s->why, "%s: SIGINT", t - last >= idle ? "sin salida" : "demasiado largo");
            kill(pid, SIGINT);
            sent = 1, killed_at = t;
        } else if (sent == 1 && t - killed_at >= 5) {
            kill(pid, SIGKILL);
            sent = 2, killed_at = t;
            strncat(s->why, ", SIGKILL", sizeof s->why - strlen(s->why) - 1);
        } else if (sent == 2 && t - killed_at >= 10) {
            /* still there after SIGKILL: it sleeps in the kernel; the run ends without waiting for it */
            close(fd[0]);
            s->verdict = ST_STUCK, s->code = 0, s->secs = t - t0;
            strncat(s->why, "; sigue vivo tras SIGKILL (atascado en el kernel)", sizeof s->why - strlen(s->why) - 1);
            return;
        }
    }
    /* what the child left in the pipe */
    for (;;) {
        char buf[4096];
        ssize_t n = read(fd[0], buf, sizeof buf);
        if (n <= 0)
            break;
        out2(log, buf, (size_t) n);
    }
    close(fd[0]);
    s->secs = now_s() - t0;
    if (sent) {
        s->verdict = ST_TIMEOUT;
        s->code = WIFSIGNALED(status) ? WTERMSIG(status) : WIFEXITED(status) ? WEXITSTATUS(status) : -1;
    } else if (WIFSIGNALED(status)) {
        s->verdict = ST_CRASH, s->code = WTERMSIG(status);
        snprintf(s->why, sizeof s->why, "señal %d (%s)", s->code, strsignal(s->code));
    } else {
        s->code = WIFEXITED(status) ? WEXITSTATUS(status) : -1;
        s->verdict = s->code == 0 ? ST_PASS : ST_FAIL;
        if (s->code)
            snprintf(s->why, sizeof s->why, "salida %d", s->code);
    }
}

static void usage(void)
{
    fprintf(stderr, "usage: nvga_ctl all [--only s1,s2,...] [--skip s1,...] [--ce MiB[,MiB...]] [--frames N] [--idle S]"
                    " [--max S] [--log DIR]\n  stages: publish surf hold cpulock ce flip (ce and flip need sudo)\n");
}

int nvga_ctl_all(int argc, char **argv)
{
    const char *only = NULL, *skip = NULL, *ce = "40,256", *frames = "240", *logdir = NULL;
    int idle = 60, max = 300;
    for (int i = 2; i < argc; i += 2) {
        const char *a = argv[i], *v = i + 1 < argc ? argv[i + 1] : NULL;
        if (!v) {
            usage();
            return 2;
        }
        if (!strcmp(a, "--only"))
            only = v;
        else if (!strcmp(a, "--skip"))
            skip = v;
        else if (!strcmp(a, "--ce"))
            ce = v;
        else if (!strcmp(a, "--frames"))
            frames = v;
        else if (!strcmp(a, "--idle"))
            idle = atoi(v);
        else if (!strcmp(a, "--max"))
            max = atoi(v);
        else if (!strcmp(a, "--log"))
            logdir = v;
        else {
            usage();
            return 2;
        }
    }
    if (!known(only) || !known(skip) || idle <= 0 || max <= 0 || atoi(frames) <= 0) {
        usage();
        return 2;
    }

    /* the plan */
    struct stage st[ALL_MAX_STAGES];
    unsigned n = 0;
    memset(st, 0, sizeof st);
    static const char *const order[] = { "publish", "surf", "hold", "cpulock" };
    for (unsigned i = 0; i < 4; i++)
        if ((!only || listed(only, order[i])) && !listed(skip, order[i]))
            snprintf(st[n++].name, sizeof st[0].name, "%s", order[i]);
    if ((!only || listed(only, "ce")) && !listed(skip, "ce")) {
        for (const char *p = ce; *p && n < ALL_MAX_STAGES - 1;) {
            const char *e = strchr(p, ',');
            size_t len = e ? (size_t) (e - p) : strlen(p);
            unsigned long mib = strtoul(p, NULL, 10);
            if (!len || len >= sizeof st[0].arg || mib == 0) {
                usage();
                return 2;
            }
            snprintf(st[n].name, sizeof st[0].name, "ce");
            snprintf(st[n].arg, sizeof st[0].arg, "%lu", mib);
            st[n++].root = 1;
            if (!e)
                break;
            p = e + 1;
        }
    }
    if ((!only || listed(only, "flip")) && !listed(skip, "flip")) {
        snprintf(st[n].name, sizeof st[0].name, "flip");
        snprintf(st[n].arg, sizeof st[0].arg, "%d", atoi(frames));
        st[n++].root = 1;
    }
    if (!n) {
        usage();
        return 2;
    }

    char self[4096];
    if (all_self_path(self, sizeof self)) {
        printf("FAIL  all: no se encuentra el propio nvga_ctl\n");
        return 1;
    }
    FILE *sum = NULL;
    if (logdir) {
        mkdir(logdir, 0755);
        char p[4096];
        snprintf(p, sizeof p, "%s/resumen.txt", logdir);
        sum = fopen(p, "w");
        if (!sum) {
            printf("FAIL  all: no se puede escribir en %s\n", logdir);
            return 1;
        }
    }
    const int root = all_is_root();
    const time_t began = time(NULL);
    const int ws0 = all_ws_pid();
    const int xid0 = all_xid_count(began);
    say(sum, "==== nvga_ctl all: %u etapas, %s, WindowServer %d, Xid en el log al empezar: %d\n", n,
        root ? "root" : "sin root (ce y flip se saltan)", ws0, xid0);

    const char *stopped = NULL;
    char stop_why[160] = "";
    int xid_seen = xid0 > 0 ? xid0 : 0;
    for (unsigned i = 0; i < n; i++) {
        struct stage *s = &st[i];
        if (stopped) {
            s->verdict = ST_SKIP;
            snprintf(s->why, sizeof s->why, "parado: %s", stop_why);
            continue;
        }
        if (s->root && !root) {
            s->verdict = ST_SKIP;
            snprintf(s->why, sizeof s->why, "necesita sudo");
            continue;
        }
        FILE *log = NULL;
        if (logdir) {
            char p[4096];
            snprintf(p, sizeof p, "%s/%u-%s%s%s.txt", logdir, i + 1, s->name, s->arg[0] ? "-" : "", s->arg);
            log = fopen(p, "w");
        }
        say(log, "\n==== [%u/%u] nvga_ctl %s %s\n", i + 1, n, s->name, s->arg);
        run_stage(self, s, idle, max, log);
        say(log, "==== [%u/%u] %s %s: %s%s%s (%.1f s)\n", i + 1, n, s->name, s->arg, verdict_name[s->verdict],
            s->why[0] ? ", " : "", s->why, s->secs);
        if (log)
            fclose(log);
        if (s->verdict == ST_STUCK) {
            stopped = s->name;
            snprintf(stop_why, sizeof stop_why, "%s atascado en el kernel", s->name);
            for (unsigned j = i + 1; j < n; j++) {   /* do not wait for it, nor run anything after it */
                st[j].verdict = ST_SKIP;
                snprintf(st[j].why, sizeof st[j].why, "parado: %s", stop_why);
            }
            break;
        }
        if (s->verdict == ST_TIMEOUT || s->verdict == ST_CRASH) {
            stopped = s->name;
            snprintf(stop_why, sizeof stop_why, "%s %s", s->name, verdict_name[s->verdict]);
        }
        const int x = all_xid_count(began);
        if (x > xid_seen) {
            stopped = s->name;
            snprintf(stop_why, sizeof stop_why, "%d Xid nuevo(s) en el log tras %s", x - xid_seen, s->name);
            xid_seen = x;
        } else if (x < 0) {
            say(sum, "INFO  all: no se pudo leer el log para buscar Xid tras %s\n", s->name);
        }
        const int ws = all_ws_pid();
        if (ws0 && ws != ws0) {
            stopped = s->name;
            snprintf(stop_why, sizeof stop_why, "WindowServer %s tras %s (pid %d -> %d)", ws ? "reiniciado" : "caído",
                     s->name, ws0, ws);
        }
    }
    unsigned npass = 0, nfail = 0, nskip = 0;
    say(sum, "\n==== resumen nvga_ctl all\n");
    for (unsigned i = 0; i < n; i++) {
        const struct stage *s = &st[i];
        const int v = s->verdict;
        char label[40];
        snprintf(label, sizeof label, "%s%s%s", s->name, s->arg[0] ? " " : "", s->arg);
        say(sum, "%-8s %-12s %6.1f s  %s\n", verdict_name[v], label, s->secs, s->why);
        if (v == ST_PASS)
            npass++;
        else if (v == ST_SKIP)
            nskip++;
        else
            nfail++;
    }
    const int rc = nfail || stopped ? 1 : nskip ? 3 : 0;
    say(sum, "%s: %u PASS, %u con fallo, %u saltadas%s%s\n", rc == 0 ? "PASS" : rc == 3 ? "INCOMPLETO" : "FAIL", npass,
        nfail, nskip, stopped ? "; parado: " : "", stopped ? stop_why : "");
    if (sum)
        fclose(sum);
    return rc;
}
