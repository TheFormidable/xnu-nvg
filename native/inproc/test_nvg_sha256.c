/* nvg_sha256() must give CC_SHA256()'s digest for every length and alignment. With file arguments: also on those files,
 * with the time of each implementation. Build: clang -O2 -arch x86_64 test_nvg_sha256.c -o test_nvg_sha256 */
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include "nvg_sha256.h"

static double ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1e3 + t.tv_nsec / 1e6; }
static int same(const unsigned char *p, size_t n) {
    unsigned char a[32], b[32];
    nvg_sha256(p, n, a); CC_SHA256(p, (CC_LONG)n, b);
    return !memcmp(a, b, 32);
}
int main(int argc, char **argv) {
    static unsigned char buf[1 << 20];
    unsigned long x = 0x9e3779b97f4a7c15ul; int bad = 0, n_ok = 0;
    for (size_t i = 0; i < sizeof buf; i++) { x = x * 6364136223846793005ul + 1; buf[i] = (unsigned char)(x >> 56); }
    for (size_t n = 0; n <= 4096; n++) for (size_t o = 0; o < 3; o++) { if (same(buf + o, n)) n_ok++; else bad++; }
    for (size_t n = sizeof buf - 200; n <= sizeof buf - 3; n++) { if (same(buf + 3, n)) n_ok++; else bad++; }
    double a = 0, b = 0; size_t all = 0;
    for (int i = 1; i < argc; i++) {
        int fd = open(argv[i], O_RDONLY); struct stat st;
        if (fd < 0 || fstat(fd, &st)) { perror(argv[i]); return 2; }
        unsigned char *p = mmap(NULL, (size_t)st.st_size, PROT_READ, MAP_PRIVATE, fd, 0), d[32], e[32];
        close(fd);
        volatile unsigned s = 0; for (off_t k = 0; k < st.st_size; k += 4096) s += p[k];
        double t = ms(); nvg_sha256(p, (size_t)st.st_size, d); a += ms() - t;
        t = ms(); CC_SHA256(p, (CC_LONG)st.st_size, e); b += ms() - t;
        if (memcmp(d, e, 32)) bad++; else n_ok++;
        all += (size_t)st.st_size; munmap(p, (size_t)st.st_size);
    }
    printf("sha-ni=%d iguales=%d distintos=%d\n", nvg_sha256_has_ni(), n_ok, bad);
    if (all) printf("%.0f MB: nvg_sha256 %.0f ms, CC_SHA256 %.0f ms\n", all / 1e6, a, b);
    return bad != 0;
}
