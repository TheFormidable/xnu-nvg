/* SPDX-License-Identifier: GPL-3.0-only
 *
 * Is what RAM holds of macOS's shared library cache still what Apple signed? On 23-dic a page of it went bad in RAM
 * and nobody saw what had been written there. Each file of the cache carries the SHA-256 of all its pages (its code
 * signature): this compares the pages that are in RAM with it and saves the ones that differ, so that their contents
 * say who wrote them. Only reads; no GPU. Run it before and after whatever is under suspicion.
 *
 *   cachecheck [-a] FILE...     -a: also bring in the pages that are not in RAM (more RAM watched the next time)
 *
 * Exit: 0 all as signed, 1 some differ (saved here as mala-NAME-OFFSET.bin), 2 a file could not be checked.
 */
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#ifdef __APPLE__
#include <CommonCrypto/CommonDigest.h>
#define SHA256(p, n, out) CC_SHA256(p, (CC_LONG)(n), out)
typedef char incore_t;
#else
#include <openssl/sha.h>
typedef unsigned char incore_t;
#endif

#define VMPAGE 4096u

static uint32_t be32(const unsigned char *p)
{
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}

static uint64_t be64(const unsigned char *p) { return (uint64_t)be32(p) << 32 | be32(p + 4); }

/* The SHA-256 code directory of an embedded signature, or NULL. */
static const unsigned char *code_directory(const unsigned char *sig, uint64_t size)
{
    uint32_t count, i;

    if (size < 12 || be32(sig) != 0xfade0cc0u)
        return NULL;
    count = be32(sig + 8);
    if (count > (size - 12) / 8)
        return NULL;
    for (i = 0; i < count; i++) {
        uint64_t at = be32(sig + 12 + 8 * i + 4);
        const unsigned char *cd = sig + at;

        if (at > size || size - at < 64 || be32(cd) != 0xfade0c02u || cd[36] != 32 || cd[37] != 2)
            continue;
        if (cd[39] < 12 || cd[39] > 16 || be32(cd + 16) > size - at || be32(cd + 28) > (size - at - be32(cd + 16)) / 32)
            continue;
        return cd;
    }
    return NULL;
}

static void save(const char *path, uint64_t off, const unsigned char *p, size_t n)
{
    const char *base = strrchr(path, '/');
    char name[512];
    FILE *f;

    snprintf(name, sizeof(name), "mala-%s-%llx.bin", base ? base + 1 : path, (unsigned long long)off);
    f = fopen(name, "wb");
    if (f == NULL || fwrite(p, 1, n, f) != n)
        printf("  no se pudo guardar %s\n", name);
    if (f != NULL)
        fclose(f);
}

static int check(const char *path, int all, unsigned long long *seen, unsigned long long *wrong)
{
    unsigned char head[0x40], *sig, *buf, h[32];
    const unsigned char *cd, *hashes;
    uint64_t sigoff, sigsize, limit, page, slots, i;
    struct stat st;
    incore_t *in;
    void *map;
    int fd = open(path, O_RDONLY);

    if (fd < 0 || fstat(fd, &st) || pread(fd, head, sizeof(head), 0) != (ssize_t)sizeof(head)) {
        printf("%s: %s\n", path, strerror(errno));
        return -1;
    }
    memcpy(&sigoff, head + 0x28, 8);   /* dyld_cache_header: codeSignatureOffset, codeSignatureSize */
    memcpy(&sigsize, head + 0x30, 8);
    if (memcmp(head, "dyld_v1", 7) != 0 || sigsize < 12 || sigsize > (64u << 20) || sigoff > (uint64_t)st.st_size ||
        sigsize > (uint64_t)st.st_size - sigoff) {
        printf("%s: no es una cache de dyld firmada\n", path);
        return -1;
    }
    sig = malloc(sigsize);
    if (sig == NULL || pread(fd, sig, sigsize, (off_t)sigoff) != (ssize_t)sigsize ||
        (cd = code_directory(sig, sigsize)) == NULL) {
        printf("%s: firma no legible\n", path);
        return -1;
    }
    page = 1ull << cd[39];
    slots = be32(cd + 28);
    hashes = cd + be32(cd + 16);
    limit = be32(cd + 8) >= 0x20300u && be64(cd + 56) != 0 ? be64(cd + 56) : be32(cd + 32);
    if (limit > (uint64_t)st.st_size)
        limit = (uint64_t)st.st_size;
    map = mmap(NULL, limit, PROT_READ, MAP_SHARED, fd, 0);
    in = calloc(limit / VMPAGE + 1, sizeof(*in));
    buf = malloc(page);
    if (map == MAP_FAILED || in == NULL || buf == NULL || mincore(map, limit, in) != 0) {
        printf("%s: %s\n", path, strerror(errno));
        return -1;
    }
    for (i = 0; i < slots && i * page < limit; i++) {
        uint64_t off = i * page, n = limit - off < page ? limit - off : page, k;
        int resident = all;
        ssize_t got;

        for (k = off / VMPAGE; k <= (off + n - 1) / VMPAGE; k++)
            resident |= in[k] & 1;
        if (!resident)
            continue;
        ++*seen;
        got = pread(fd, buf, n, (off_t)off);
        if (got == (ssize_t)n) {
            SHA256(buf, n, h);
            if (memcmp(h, hashes + 32 * i, 32) == 0)
                continue;
            printf("MAL %s +0x%llx: no es lo firmado; guardada\n", path, (unsigned long long)off);
            save(path, off, buf, n);
        } else {
            printf("MAL %s +0x%llx: lectura: %s; se guardan las partes que siguen en RAM\n", path,
                   (unsigned long long)off, got < 0 ? strerror(errno) : "corta");
            for (k = off / VMPAGE; k <= (off + n - 1) / VMPAGE; k++)
                if (in[k] & 1)   /* in RAM: reading it through the mapping asks the disk for nothing */
                    save(path, k * VMPAGE, (unsigned char *)map + k * VMPAGE, VMPAGE);
        }
        ++*wrong;
    }
    munmap(map, limit);
    free(in);
    free(buf);
    free(sig);
    close(fd);
    return 0;
}

int main(int argc, char **argv)
{
    unsigned long long seen = 0, wrong = 0;
    int i = 1, all = 0, failed = 0;

    if (i < argc && strcmp(argv[i], "-a") == 0)
        all = 1, i++;
    if (i >= argc) {
        fprintf(stderr, "uso: cachecheck [-a] FICHERO...\n");
        return 2;
    }
    for (; i < argc; i++)
        failed |= check(argv[i], all, &seen, &wrong) != 0;
    printf("paginas comprobadas: %llu, MAL: %llu\n", seen, wrong);
    return wrong != 0 ? 1 : failed ? 2 : 0;
}
