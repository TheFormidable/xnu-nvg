/* A stderr pipe that nobody reads must never block a note (java's system_profiler pipe, Minecraft did not start), and
 * with nobody asking for them the notes stay out of the program's stderr (CMake read them as a CUDA program's answer). */
#include <assert.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/wait.h>
#include <unistd.h>
#include "../nvg_note.h"

/* what a program with this environment writes on stderr: SWITCH, or none when it is NULL */
static long written(const char *name, const char *value)
{
    FILE *f = tmpfile(); assert(f);
    pid_t c = fork(); assert(c >= 0);
    if (!c) {
        unsetenv("NVG_STDERR"); if (name) setenv(name, value, 1);
        dup2(fileno(f), 2);
        fprintf(stderr, "NVG_X_REFUSED size=1\n"); fprintf(stderr, "NVG_X_NATIVE rc=0\n"); fprintf(stdout, "%s", "");
        FILE *own = tmpfile(); fprintf(own, "%s", "seven..");   /* a file of the program's is written whatever is asked */
        _exit(fflush(own) || lseek(fileno(own), 0, SEEK_END) != 7);
    }
    int st; assert(waitpid(c, &st, 0) == c && st == 0);
    long n = lseek(fileno(f), 0, SEEK_END); fclose(f); return n;
}
int main(void)
{
    int p[2];
    assert(written(NULL, NULL) == 0);
    assert(written("NVG_STDERR", "1") == 39 && written("NVG_STDERR", "0") == 0);
    assert(written("NVG_IO_TRACE", "1") == 39 && written("NVG_SLOW_US", "500") == 39);   /* who asks for a trace gets it */
    assert(written("NVG_IO_TRACE", "0") == 0 && written("NVG_OPTIONAL_CUDA", "1") == 0);
    assert(nvg_note_worth("NVG_X_REFUSED a=1") == 2 && nvg_note_worth("NVG_X_NATIVE rc=5 status=0x0") == 2 && nvg_note_worth("NVG_X_NATIVE rc=0 status=0x1f") == 2);
    assert(nvg_note_worth("NVG_SYSCALL_UNSUPPORTED nr=3") == 1 && nvg_note_worth("NVG_VA_ROOT_GONE client=0x1") == 1 && nvg_note_worth("NVG_X_NATIVE rc=0 status=0x0") == 0);
    setenv("NVG_STDERR", "1", 1);
    alarm(10);   /* a blocked write ends the test */
    assert(!pipe(p) && dup2(p[1], 2) == 2);
    for (int i = 0; i < 5000; i++) fprintf(stderr, "nvg: note %d with enough text to fill the pipe soon enough\n", i);
    char big[3000];
    for (unsigned i = 0; i < sizeof big - 1; i++) big[i] = 'x';
    big[sizeof big - 1] = 0;
    fprintf(stderr, "%s\n", big);
    char buf[64];
    ssize_t r = read(p[0], buf, sizeof buf);   /* and what had room did arrive */
    assert(r > 0 && buf[0] == 'n');
    FILE *f = tmpfile();
    assert(f && dup2(fileno(f), 2) == 2);
    for (int i = 0; i < 100; i++) fprintf(stderr, "x\n");
    assert(lseek(2, 0, SEEK_END) == 200);   /* a file gets every line */
    puts("PASS test_note_pipe");
    return 0;
}
