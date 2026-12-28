/* SPDX-License-Identifier: GPL-3.0-only
 *
 * What changed in a block whose checksum went wrong in RAM. APFS logs the good and the bad SHA-256 of the block
 * ("apfs_announce_hash_mismatch: ... expected E, got G"); the good block is still on the disk. This changes the good
 * block in the ways memory goes wrong and says which one gives G. Only reads files; no GPU.
 *
 *   ramhash E G OFFSET FILE...      the block is the 16384 bytes at OFFSET of the FILE where they hash to E
 *
 * Exit: 0 a change that gives G was found, 1 none of those tried does, 2 no file has the good block, 3 usage.
 */
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#ifdef __APPLE__
#include <CommonCrypto/CommonDigest.h>
#define SHA256_CTX    CC_SHA256_CTX
#define SHA256_Init   CC_SHA256_Init
#define SHA256_Update CC_SHA256_Update
#define SHA256_Final  CC_SHA256_Final
#else
#define OPENSSL_SUPPRESS_DEPRECATED
#include <openssl/sha.h>
#endif

#define BLOCK 16384u
#define LINE  64u   /* SHA-256's own block: one saved state before each */

static unsigned char good[BLOCK], work[BLOCK], want[32], bad[32];
static SHA256_CTX before[BLOCK / LINE];

static int hex32(const char *s, unsigned char *out)
{
    unsigned v;

    if (strlen(s) != 64)
        return -1;
    for (int i = 0; i < 32; i++) {
        if (sscanf(s + 2 * i, "%2x", &v) != 1)
            return -1;
        out[i] = (unsigned char)v;
    }
    return 0;
}

static void hash(const unsigned char *p, unsigned char *out)
{
    SHA256_CTX c;

    SHA256_Init(&c);
    SHA256_Update(&c, p, BLOCK);
    SHA256_Final(out, &c);
}

/* work differs from good only from byte `from` on: go on from the state saved before its line. */
static int gives_bad(unsigned from)
{
    unsigned line = from / LINE;
    unsigned char h[32];
    SHA256_CTX c = before[line];

    SHA256_Update(&c, work + line * LINE, BLOCK - line * LINE);
    SHA256_Final(h, &c);
    return memcmp(h, bad, 32) == 0;
}

static int found(const char *what, unsigned at, unsigned long long v)
{
    printf("ENCONTRADO: %s, byte %u del bloque (pagina %u, desplazamiento 0x%x), valor 0x%llx\n", what, at, at / 4096,
           at % 4096, v);
    return 0;
}

static int search(void)
{
    static const unsigned char fills[] = { 0x00, 0xff, 0xaa, 0x55, 0xde };
    SHA256_CTX c;
    unsigned at, i, j, n;

    SHA256_Init(&c);
    for (i = 0; i < BLOCK / LINE; i++) {
        before[i] = c;
        SHA256_Update(&c, good + i * LINE, LINE);
    }
    memcpy(work, good, BLOCK);

    puts("un bit cambiado...");
    fflush(stdout);
    for (at = 0; at < BLOCK; at++) {
        for (i = 0; i < 8; i++) {
            work[at] = good[at] ^ (unsigned char)(1u << i);
            if (gives_bad(at))
                return found("UN SOLO BIT", at, 1u << i);
        }
        work[at] = good[at];
    }

    puts("un tramo alineado con un mismo byte, o una pagina o linea en el sitio de otra...");
    fflush(stdout);
    for (n = 1; n <= BLOCK; n *= 2)
        for (at = 0; at < BLOCK; at += n) {
            for (i = 0; i < sizeof(fills); i++) {
                memset(work + at, fills[i], n);
                if (gives_bad(at)) {
                    printf("tramo de %u bytes; ", n);
                    return found("TRAMO RELLENO", at, fills[i]);
                }
            }
            for (j = 0; n >= LINE && j < BLOCK; j += n) {
                memcpy(work + at, good + j, n);
                if (gives_bad(at)) {
                    printf("tramo de %u bytes; ", n);
                    return found("TRAMO COPIADO DE OTRO", at, j);
                }
            }
            memcpy(work + at, good + at, n);
        }

    puts("un tramo cualquiera (de 16 en 16 bytes) a ceros o a unos...");
    fflush(stdout);
    for (i = 0; i < 2; i++)
        for (at = 0; at < BLOCK; at += 16) {
            for (j = at; j < BLOCK; j += 16) {
                memset(work + j, fills[i], 16);
                if (gives_bad(at)) {
                    printf("tramo de %u bytes; ", j + 16 - at);
                    return found("TRAMO RELLENO", at, fills[i]);
                }
            }
            memcpy(work + at, good + at, BLOCK - at);
        }

    puts("una palabra de 4 u 8 bytes con un contador pequeno...");
    fflush(stdout);
    for (n = 4; n <= 8; n += 4)
        for (at = 0; at < BLOCK; at += n) {
            for (unsigned long long v = 1; v < 1024; v++) {
                memcpy(work + at, &v, n);
                if (gives_bad(at)) {
                    printf("palabra de %u bytes; ", n);
                    return found("CONTADOR ESCRITO", at, v);
                }
            }
            memcpy(work + at, good + at, n);
        }

    puts("dos bits en la misma palabra de 8 bytes...");
    fflush(stdout);
    for (at = 0; at < BLOCK; at += 8) {
        unsigned long long w, x;

        memcpy(&w, good + at, 8);
        for (i = 0; i < 64; i++)
            for (j = i + 1; j < 64; j++) {
                x = w ^ (1ull << i) ^ (1ull << j);
                memcpy(work + at, &x, 8);
                if (gives_bad(at))
                    return found("DOS BITS DE UNA PALABRA", at, w ^ x);
            }
        memcpy(work + at, good + at, 8);
    }
    puts("NINGUNO: el cambio es mas grande o distinto de lo probado");
    return 1;
}

int main(int argc, char **argv)
{
    unsigned char h[32];
    off_t off;

    if (argc < 5 || hex32(argv[1], want) || hex32(argv[2], bad)) {
        fprintf(stderr, "uso: ramhash ESPERADO OBTENIDO DESPLAZAMIENTO FICHERO...\n");
        return 3;
    }
    off = (off_t)strtoull(argv[3], NULL, 0);
    for (int i = 4; i < argc; i++) {
        int fd = open(argv[i], O_RDONLY);
        ssize_t n = fd < 0 ? -1 : pread(fd, good, BLOCK, off);

        if (n != (ssize_t)BLOCK)
            printf("%s: leidos %zd bytes: %s\n", argv[i], n, n < 0 ? strerror(errno) : "fichero mas corto");
        if (fd >= 0)
            close(fd);
        if (n != (ssize_t)BLOCK)
            continue;
        hash(good, h);
        if (memcmp(h, bad, 32) == 0) {
            FILE *f = fopen("bloque-malo.bin", "wb");

            if (f != NULL) {
                fwrite(good, 1, BLOCK, f);
                fclose(f);
            }
            printf("%s: EL BLOQUE MALO ESTA AHORA MISMO EN RAM (copia en bloque-malo.bin)\n", argv[i]);
            return 0;
        }
        if (memcmp(h, want, 32) == 0) {
            printf("bloque bueno en %s\n", argv[i]);
            return search();
        }
    }
    puts("ningun fichero tiene el bloque bueno en ese desplazamiento");
    return 2;
}
