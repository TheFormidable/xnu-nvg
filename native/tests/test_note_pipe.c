/* A stderr pipe that nobody reads must never block a note (java's system_profiler pipe, Minecraft did not start). */
#include <assert.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include "../nvg_note.h"

int main(void)
{
    int p[2];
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
