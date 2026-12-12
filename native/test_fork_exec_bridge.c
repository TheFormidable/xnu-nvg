/* Host test of fork_exec_bridge.c with a simulated NGX core: the parent half of libnvidia-ngx.so.620.70.06
 * LaunchNGXUpdater (core+0xaa516..0xaa5bd) over the guest descriptor bridges, and its reference call made from a frame
 * with the same layout (int pipefd[2] at the caller's [rsp+8]). The site is armed at a base chosen so that the
 * simulated return address is the reviewed module offset 0xaa562.
 * Checks: a real child, the errno it writes, its exit status, no descriptor growth over N inits, glibc's atfork
 * order in the parent, and that every other fork is refused exactly as before (ENOSYS, no child). */
#ifdef __APPLE__
#define _DARWIN_C_SOURCE 1
#else
#define _GNU_SOURCE 1
#endif
#include "guest_fd.h"
#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

int *nvg_errno_location(void);
int nvg_optional_fork(void);
int nvg_fork_exec_module(const char *, uintptr_t, size_t);
unsigned long nvg_fork_exec_count(const char *);
int nvg___register_atfork(void (*)(void), void (*)(void), void (*)(void), void *);

#define NGX_SHA "68ac7184bfc27f6b6fef1080a2054ae9919ef8c825421b4722d517c789e88942"
#define NGX_FORK_RETURN 0xaa562u

/* The previous behavior, unchanged in optional_bridge.c: refuse with ENOSYS. */
static unsigned refused;
int nvg_optional_fork_refused(void) { refused++; *nvg_errno_location() = 38; return -1; }

/* int sim_fork_call(const int pipefd[2]): copies the pair to [rsp+8] and calls fork through the bridge, like
 * core+0xaa55d. sim_fork_ret is the return address. */
#ifdef __APPLE__
#define S(x) "_" #x
#define PLT ""
#else
#define S(x) #x
#define PLT "@PLT"
#endif
int sim_fork_call(const int *pipefd);
extern char sim_fork_ret[];
__asm__(".text\n"
        ".globl " S(sim_fork_call) "\n"
        S(sim_fork_call) ":\n"
        "  push %rbx\n"
        "  sub $16, %rsp\n"
        "  mov (%rdi), %rax\n"
        "  mov %rax, 8(%rsp)\n"
        "  call " S(nvg_optional_fork) PLT "\n"
        ".globl " S(sim_fork_ret) "\n"
        S(sim_fork_ret) ":\n"
        "  add $16, %rsp\n"
        "  pop %rbx\n"
        "  ret\n");

/* The parent of LaunchNGXUpdater. Returns the 4-byte value read (0: EOF, the updater was launched), or -1 when reference
 * failed: then, like NGX, the pipe is left open. */
static int sim_launch(int *child, int cloexec_write_end) {
    int p[2];
    assert(!nvg_guest_pipe2(p, 0));
    int f = nvg_guest_fcntl(p[1], 1, 0);
    assert(f >= 0);
    if (cloexec_write_end) assert(!nvg_guest_fcntl(p[1], 2, f | 1));
    int pid = sim_fork_call(p);
    if (pid < 0) return -1;
    *child = pid;
    assert(!nvg_guest_close(p[1]));
    int e = 0;
    long r;
    do r = nvg_guest_read(p[0], &e, 4); while (r == -1 && (*nvg_errno_location() == 4 || *nvg_errno_location() == 11));
    assert(r == 4 || r == 0);
    assert(!nvg_guest_close(p[0]));
    return r == 0 ? 0 : e;
}

static int host_fds(void) { int n = 0; for (int i = 0; i < 4096; i++) if (fcntl(i, F_GETFD) >= 0) n++; return n; }
static int guest_fds(void) {
    int saved = *nvg_errno_location(), n = 0;
    for (int i = 0; i < NVG_SPAWN_FD_LIMIT; i++) if (nvg_guest_getfd(i) >= 0) n++;
    *nvg_errno_location() = saved; return n;
}
static void reap(int pid, int want_status) {
    int st = 0;
    assert(waitpid(pid, &st, 0) == pid && WIFEXITED(st) && WEXITSTATUS(st) == want_status);
}
static void no_children(void) {
    int st; errno = 0;
    assert(waitpid(-1, &st, WNOHANG) == -1 && errno == ECHILD);
}
static unsigned prepared, parented, childed;
static void on_prepare(void) { prepared++; }
static void on_parent(void) { parented++; }
static void on_child(void) { childed++; }

int main(void) {
    char root[] = "/tmp/nvg-fork-exec-XXXXXX";
    assert(mkdtemp(root));
    char empty[256], full[256], path[1024], cand[512];
    snprintf(empty, sizeof empty, "%s/empty", root);
    snprintf(full, sizeof full, "%s/full", root);
    assert(!mkdir(empty, 0755) && !mkdir(full, 0755));
    snprintf(path, sizeof path, "%s", empty);
    assert(!setenv("PATH", path, 1));
    int pid = 0;

    /* 1. Not armed: the old refusal, and the old leak of the guest's pipe (2 guest descriptors per init). */
    int g0 = guest_fds(), h0 = host_fds();
    assert(sim_launch(&pid, 1) == -1 && *nvg_errno_location() == 38 && refused == 1);
    assert(guest_fds() == g0 + 2 && host_fds() == h0 + 2);
    no_children();
    for (int i = 0; i < NVG_SPAWN_FD_LIMIT; i++) if (nvg_guest_getfd(i) >= 0 && i >= g0) nvg_guest_close(i);   /* the test cleans what NGX leaks */
    assert(guest_fds() == g0 && host_fds() == h0);
    puts("FORK_EXEC unarmed: refused with ENOSYS, NGX leaks its pipe (the known issue)");

    /* 2. Arming: only the reviewed file, only inside its span. */
    uintptr_t base = (uintptr_t)sim_fork_ret - NGX_FORK_RETURN;
    assert(nvg_fork_exec_module("0000", base, 0x600000) == 0);
    assert(nvg_fork_exec_module(NGX_SHA, base, NGX_FORK_RETURN) == 0);
    assert(nvg_fork_exec_module(NULL, base, 1) == -22);
    assert(nvg_fork_exec_module(NGX_SHA, base, 0x600000) == 1);

    /* 3. N inits: a real child each time, ENOENT reported through the pipe, exit status 1, descriptors unchanged. */
    assert(!nvg___register_atfork(on_prepare, on_parent, on_child, NULL));
    enum { N = 16 };
    int kids[N];
    g0 = guest_fds(); h0 = host_fds();
    unsigned refused0 = refused;
    for (int i = 0; i < N; i++) {
        *nvg_errno_location() = 1234;
        int e = sim_launch(&kids[i], 1);
        assert(e == 2);                                  /* ENOENT, what the Linux child writes */
        assert(kids[i] > 0 && kids[i] != getpid());
        assert(guest_fds() == g0 && host_fds() == h0);
    }
    assert(refused == refused0 && nvg_fork_exec_count("LaunchNGXUpdater") == N);
    assert(prepared == N && parented == N && childed == 0);
    for (int i = 0; i < N; i++) reap(kids[i], 1);     /* NGX never waits; the test checks each child is real */
    no_children();
    printf("FORK_EXEC armed: %d inits, %d real children (exit 1), errno 2 read, guest fds %d and host fds %d unchanged\n",
           N, N, g0, h0);

    /* 4. glibc's search: a non-directory element (ENOTDIR) is skipped, the result is still ENOENT. */
    char file_elem[512];
    snprintf(file_elem, sizeof file_elem, "%s/plain", root);
    int pf = open(file_elem, O_CREAT | O_WRONLY, 0644);
    assert(pf >= 0); close(pf);
    snprintf(path, sizeof path, "%s:%s", file_elem, empty);
    assert(!setenv("PATH", path, 1));
    assert(sim_launch(&pid, 1) == 2);
    reap(pid, 1);

    /* 5. Outside the reviewed subset: refused exactly as before, no child. */
    /* 5a. A candidate exists on the search path (even a non-executable file). */
    snprintf(cand, sizeof cand, "%s/nvidia-ngx-updater", full);
    pf = open(cand, O_CREAT | O_WRONLY, 0644);
    assert(pf >= 0); close(pf);
    snprintf(path, sizeof path, "%s:%s", empty, full);
    assert(!setenv("PATH", path, 1));
    g0 = guest_fds(); h0 = host_fds(); refused0 = refused;
    assert(sim_launch(&pid, 1) == -1 && *nvg_errno_location() == 38 && refused == refused0 + 1);
    no_children();
    for (int i = 0; i < NVG_SPAWN_FD_LIMIT; i++) if (nvg_guest_getfd(i) >= 0 && i >= g0) nvg_guest_close(i);
    assert(!setenv("PATH", empty, 1));
    /* 5b. The write end is not close-on-exec: not the reviewed sequence. */
    g0 = guest_fds(); refused0 = refused;
    assert(sim_launch(&pid, 0) == -1 && *nvg_errno_location() == 38 && refused == refused0 + 1);
    no_children();
    for (int i = 0; i < NVG_SPAWN_FD_LIMIT; i++) if (nvg_guest_getfd(i) >= 0 && i >= g0) nvg_guest_close(i);
    /* 5c. Any other caller of fork: refused, no child. */
    refused0 = refused;
    assert(nvg_optional_fork() == -1 && *nvg_errno_location() == 38 && refused == refused0 + 1);
    no_children();
    /* 5d. The same frame shape at a site not armed (another module base): refused. */
    assert(nvg_fork_exec_module(NGX_SHA, base + 0x1000, 0x600000) == 1);   /* re-armed elsewhere */
    g0 = guest_fds(); refused0 = refused;
    assert(sim_launch(&pid, 1) == -1 && refused == refused0 + 1);
    no_children();
    for (int i = 0; i < NVG_SPAWN_FD_LIMIT; i++) if (nvg_guest_getfd(i) >= 0 && i >= g0) nvg_guest_close(i);
    assert(prepared == N + 1 && parented == N + 1 && childed == 0);
    puts("FORK_EXEC refusals: existing candidate, write end without CLOEXEC, other callers, unarmed site: ENOSYS, no child");

    unlink(cand); unlink(file_elem); rmdir(full); rmdir(empty); rmdir(root);
    puts("FORK_EXEC_FIXTURE PASS: LaunchNGXUpdater gets a real child, Linux errno via its pipe, no descriptor growth");
    return 0;
}
