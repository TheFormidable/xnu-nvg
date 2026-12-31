// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de attr_get (native/pthread_bridge.c), escrita por Qwen4 */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/pthread_bridge.c"

/* Prueba de attr_get()  (native/pthread_bridge.c)
 * Contrato verificado:
 *   attr_get(NULL) -> -1
 *   attr_get(p)    -> los 4 bytes apuntados por p, interpretados como int32_t
 *                     (memcpy: solo consume 4 bytes y no escribe en el origen)
 * Se compila justo después del #include del archivo fuente.
 */
#include <assert.h>
#include <limits.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#if defined(__BYTE_ORDER__) && defined(__ORDER_BIG_ENDIAN__) && (__BYTE_ORDER__ == __ORDER_BIG_ENDIAN__)
#define HOST_BE 1
#else
#define HOST_BE 0
#endif

/* Referencia independiente del mismo memcpy, para contrastar. */
static int32_t ref32(const unsigned char *b) { int32_t v; memcpy(&v, b, 4); return v; }

int main(void) {
    /* ---------- 1. caso de error: puntero NULL -> -1 ---------- */
    assert(attr_get(NULL) == -1);
    assert(attr_get((const void *)0) == -1);

    /* ---------- 2. valores normales ---------- */
    {
        int32_t z = 0;           assert(attr_get(&z) == 0);
        int32_t u = 1;           assert(attr_get(&u) == 1);
        int32_t n = -1;          assert(attr_get(&n) == -1);
        int32_t p = 127;         assert(attr_get(&p) == 127);
        int32_t q = -128;        assert(attr_get(&q) == -128);
        int32_t r = 32767;       assert(attr_get(&r) == 32767);
        int32_t s = -32768;      assert(attr_get(&s) == -32768);
        int32_t t = 0x00FF00FF;  /* 255*65536 + 255 = 16711935 */
        assert(attr_get(&t) == 16711935);
        int32_t w = 0x12345678;  /* 18*2^24 + 52*2^16 + 86*2^8 + 120 = 305419896 */
        assert(attr_get(&w) == 305419896);
    }

    /* ---------- 3. límites de int32 ---------- */
    {
        int32_t mx  = INT32_MAX;       assert(attr_get(&mx) == 2147483647);
        int32_t mn  = INT32_MIN;       assert(attr_get(&mn) == -2147483648);
        int32_t mx1 = INT32_MAX - 1;   assert(attr_get(&mx1) == 2147483646);
        int32_t mn1 = INT32_MIN + 1;   assert(attr_get(&mn1) == -2147483647);
    }

    /* ---------- 4. patrones de bytes armados a mano (orden explícito) ---------- */
    {
        unsigned char be[4] = {0x7F, 0xFF, 0xFF, 0xFF}; /* MSB primero */
        unsigned char le[4] = {0xFF, 0xFF, 0xFF, 0x7F}; /* LSB primero */
#if HOST_BE
        assert(attr_get(be) == 2147483647);   /* 0x7FFFFFFF */
        assert(attr_get(le) == -129);         /* 0xFFFFFF7F = 4294967167 -> -129 */
#else
        assert(attr_get(le) == 2147483647);   /* 0x7FFFFFFF */
        assert(attr_get(be) == -129);         /* 0xFFFFFF7F -> -129 */
#endif

        unsigned char minbe[4] = {0x80, 0x00, 0x00, 0x00}; /* 0x80000000 */
        unsigned char minle[4] = {0x00, 0x00, 0x00, 0x80};
#if HOST_BE
        assert(attr_get(minbe) == -2147483648); /* 0x80000000 */
        assert(attr_get(minle) == 128);         /* 0x00000080 */
#else
        assert(attr_get(minle) == -2147483648); /* 0x80000000 */
        assert(attr_get(minbe) == 128);         /* 0x00000080 */
#endif

        /* contraste con la referencia independiente */
        assert(attr_get(be) == ref32(be));
        assert(attr_get(le) == ref32(le));
        assert(attr_get(minbe) == ref32(minbe));
        assert(attr_get(minle) == ref32(minle));
    }

    /* ---------- 5. solo consume 4 bytes y no escribe en el origen ---------- */
    {
        unsigned char buf[12];
        int32_t v = 5;
        memcpy(buf, &v, 4);
        for (int i = 4; i < 12; i++) buf[i] = 0x01;   /* basura detrás */
        unsigned char snap[12];
        memcpy(snap, buf, sizeof snap);

        assert(attr_get(buf) == 5);
        assert(memcmp(buf, snap, sizeof buf) == 0);  /* intacto: memcpy de lectura */

        /* la basura NO se filtra al resultado: 0x01010101 = 16777216+65536+256+1 */
        assert(attr_get(buf + 4) == 16843009);
        assert(attr_get(buf + 8) == 16843009);
        assert(attr_get(buf) == ref32(buf));
    }

    /* ---------- 6. offsets sin alinear y el último offset legal ---------- */
    {
        /* b[i] = i+1 (bytes 0x01..0x10).  Con b de 16 bytes el último inicio
         * legal de una lectura de 4 bytes es 12 (12+4 == 16); leer en 13 o más
         * se saldría del buffer, así que ahí no se prueba. */
        unsigned char b[16];
        for (int i = 0; i < 16; i++) b[i] = (unsigned char)(i + 1);

#if HOST_BE
        assert(attr_get(b + 0)  == 16909060);   /* 01 02 03 04 -> 0x01020304 */
        assert(attr_get(b + 1)  == 33752069);   /* 02 03 04 05 -> 0x02030405 */
        assert(attr_get(b + 7)  == 134810123);  /* 08 09 0A 0B -> 0x08090A0B */
        assert(attr_get(b + 12) == 219025168);  /* 0D 0E 0F 10 -> 0x0D0E0F10 */
#else
        assert(attr_get(b + 0)  == 67305985);   /* 04 03 02 01 -> 0x04030201 */
        assert(attr_get(b + 1)  == 84148994);   /* 05 04 03 02 -> 0x05040302 */
        assert(attr_get(b + 7)  == 185207048);  /* 0B 0A 09 08 -> 0x0B0A0908 */
        assert(attr_get(b + 12) == 269422093);  /* 10 0F 0E 0D -> 0x100F0E0D */
#endif
        assert(attr_get(b + 1)  == ref32(b + 1));
        assert(attr_get(b + 12) == ref32(b + 12));
    }
    {
        /* Lectura en el offset 15 de un buffer de 20 bytes: sigue siendo legal
         * porque 15+4 == 19 <= 20 (índices 15..18 existen). */
        unsigned char c[20];
        for (int i = 0; i < 20; i++) c[i] = (unsigned char)(i + 1); /* 0x01..0x14 */

#if HOST_BE
        assert(attr_get(c + 15) == 269554195);  /* 10 11 12 13 -> 0x10111213 */
        assert(attr_get(c + 16) == 286397204);  /* 11 12 13 14 -> 0x11121314 */
#else
        assert(attr_get(c + 15) == 319951120);  /* 13 12 11 10 -> 0x13121110 */
        assert(attr_get(c + 16) == 336794129);  /* 14 13 12 11 -> 0x14131211 */
#endif
        assert(attr_get(c + 15) == ref32(c + 15));
        assert(attr_get(c + 16) == ref32(c + 16));
    }

    /* ---------- 7. campo a desplazamiento distinto de cero en struct real ---------- */
    {
        assert(sizeof(unsigned) >= 4);
        struct node nd;
        memset(&nd, 0, sizeof nd);
        nd.next  = 65535;
        nd.refs  = 7;
        nd.held  = 9;
        nd.clock = -3;
        assert(attr_get((const char *)&nd + offsetof(struct node, next))  == 65535);
        assert(attr_get((const char *)&nd + offsetof(struct node, refs))  == 7);
        assert(attr_get((const char *)&nd + offsetof(struct node, held))  == 9);
        assert(attr_get((const char *)&nd + offsetof(struct node, clock)) == -3);
    }

    /* ---------- 8. memoria de la propia tabla del driver ---------- */
    {
        struct node *nd = NODE(&kmutex, 3);
        nd->clock = -12345;
        assert(attr_get(&nd->clock) == -12345);
        nd->clock = 2147483647;
        assert(attr_get(&nd->clock) == 2147483647);
        nd->clock = 0;                              /* deja la tabla limpia */
    }

    /* ---------- 9. puntero const y estabilidad repetida ---------- */
    {
        const int32_t c = 99;
        assert(attr_get((const void *)&c) == 99);
        for (int i = 0; i < 1000; i++) assert(attr_get(&c) == 99);
        assert(attr_get(NULL) == -1);               /* sigue siendo -1 tras lo anterior */
    }

    printf("attr_get: ok\n");
    return 0;
}
