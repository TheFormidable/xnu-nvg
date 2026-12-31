// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_ue (metal/video/nvg_bits.h), escrita por Qwen4 */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/video/nvg_bits.h"

/* Prueba de nvg_ue() (Exp-Golomb sin signo) de metal/video/nvg_bits.h
 * Se compila justo después del #include del encabezado.
 * Todos los valores esperados están calculados a mano, bit a bit. */
#include <assert.h>
#include <stdio.h>
#include <string.h>

#define TMAX 16

typedef struct {
    int n;                        /* llamadas recibidas (aunque se desborden) */
    char name[TMAX][96];
    int64_t val[TMAX];
    int bits[TMAX];
} tlog;

static void t_cb(void *ctx, const char *name, int64_t value, int bits)
{
    tlog *t = (tlog *)ctx;
    if (t->n < TMAX) {
        snprintf(t->name[t->n], sizeof t->name[t->n], "%s", name);
        t->val[t->n] = value;
        t->bits[t->n] = bits;
    }
    t->n++;
}

int main(void)
{
    nvg_br b;
    tlog lg;
    uint32_t v;
    size_t pos_before;

    /* ------------------------------------------------------------------
     * 1) Casos normales pequeños.
     *    Códigos UE buscados:  1 | 010 | 011 | 00100 | 00101 | 00110 | 00111
     *    Valores:              0   1     2     3       4       5       6
     *    (z ceros, un '1', sufijo de z bits -> (2^z - 1) + sufijo)
     *    Flujo (27 bits): 1 010 011 00100 00101 00110 00111
     *    Bytes: 10100110 01000010 10011000 111 00000 = A6 42 98 E0
     * ------------------------------------------------------------------ */
    static const uint8_t seq[4] = { 0xA6, 0x42, 0x98, 0xE0 };
    nvg_br_init(&b, seq, sizeof seq);
    assert(b.d == seq);
    assert(b.nbits == 32 && b.pos == 0 && b.err == 0);
    assert(b.trace == NULL && b.tctx == NULL && b.nm[0] == 0);

    v = nvg_ue(&b, "v0"); assert(v == 0u); assert(b.pos == 1  && !b.err); /* 1      */
    v = nvg_ue(&b, "v1"); assert(v == 1u); assert(b.pos == 4  && !b.err); /* 010    */
    v = nvg_ue(&b, "v2"); assert(v == 2u); assert(b.pos == 7  && !b.err); /* 011    */
    v = nvg_ue(&b, "v3"); assert(v == 3u); assert(b.pos == 12 && !b.err); /* 00100  */
    v = nvg_ue(&b, "v4"); assert(v == 4u); assert(b.pos == 17 && !b.err); /* 00101  */
    v = nvg_ue(&b, "v5"); assert(v == 5u); assert(b.pos == 22 && !b.err); /* 00110  */
    v = nvg_ue(&b, "v6"); assert(v == 6u); assert(b.pos == 27 && !b.err); /* 00111  */

    /* Quedan 5 bits de relleno (00000 de 0xE0): sólo ceros -> error, pos al final. */
    v = nvg_ue(&b, "pad");
    assert(v == 0u && b.err == 1 && b.pos == 32);

    /* ------------------------------------------------------------------
     * 2) Trazas: nombre, valor y número de bits (2z+1) de cada elemento.
     * ------------------------------------------------------------------ */
    lg.n = 0;
    nvg_br_init(&b, seq, sizeof seq);
    b.trace = t_cb; b.tctx = &lg;
    assert(nvg_ue(&b, "a") == 0u);
    assert(nvg_ue(&b, "b") == 1u);
    assert(nvg_ue(&b, "c") == 2u);
    assert(nvg_ue(&b, "d") == 3u);
    assert(nvg_ue(&b, "e") == 4u);
    assert(nvg_ue(&b, "f") == 5u);
    assert(nvg_ue(&b, "g") == 6u);
    assert(!b.err);
    assert(lg.n == 7);
    assert(strcmp(lg.name[0], "a") == 0 && lg.val[0] == 0 && lg.bits[0] == 1);
    assert(strcmp(lg.name[1], "b") == 0 && lg.val[1] == 1 && lg.bits[1] == 3);
    assert(strcmp(lg.name[2], "c") == 0 && lg.val[2] == 2 && lg.bits[2] == 3);
    assert(strcmp(lg.name[3], "d") == 0 && lg.val[3] == 3 && lg.bits[3] == 5);
    assert(strcmp(lg.name[4], "e") == 0 && lg.val[4] == 4 && lg.bits[4] == 5);
    assert(strcmp(lg.name[5], "f") == 0 && lg.val[5] == 5 && lg.bits[5] == 5);
    assert(strcmp(lg.name[6], "g") == 0 && lg.val[6] == 6 && lg.bits[6] == 5);

    /* ------------------------------------------------------------------
     * 3) z = 8:  00000000 1 0000000 0  -> 255 + 0 = 255, 17 bits
     *    bits 0..7 = ceros, bit 8 = '1', bits 9..16 = sufijo (byte 2 = 0x00)
     * ------------------------------------------------------------------ */
    static const uint8_t z8a[3] = { 0x00, 0x80, 0x00 };
    lg.n = 0;
    nvg_br_init(&b, z8a, sizeof z8a);
    b.trace = t_cb; b.tctx = &lg;
    v = nvg_ue(&b, "z8");
    assert(v == 255u);
    assert(b.pos == 17 && !b.err);
    assert(lg.n == 1 && lg.val[0] == 255 && lg.bits[0] == 17);

    /* 00000000 1 0000000 1 -> sufijo = 1 -> 255 + 1 = 256 (0x80 del byte 2) */
    static const uint8_t z8b[3] = { 0x00, 0x80, 0x80 };
    nvg_br_init(&b, z8b, sizeof z8b);
    v = nvg_ue(&b, "z8b");
    assert(v == 256u);
    assert(b.pos == 17 && !b.err);

    /* ------------------------------------------------------------------
     * 4) z = 31: 31 ceros + '1' + 31 unos = 63 bits.
     *    Bytes: 00 00 00 01 FF FF FF FE
     *    valor = (2^31 - 1) + 0x7FFFFFFF = 0xFFFFFFFE
     * ------------------------------------------------------------------ */
    static const uint8_t z31[8] = { 0x00, 0x00, 0x00, 0x01, 0xFF, 0xFF, 0xFF, 0xFE };
    lg.n = 0;
    nvg_br_init(&b, z31, sizeof z31);
    b.trace = t_cb; b.tctx = &lg;
    v = nvg_ue(&b, "z31");
    assert(v == 0xFFFFFFFEu);
    assert(b.pos == 63 && !b.err);
    assert(lg.n == 1 && lg.val[0] == (int64_t)0xFFFFFFFE && lg.bits[0] == 63);

    /* ------------------------------------------------------------------
     * 5) Error: nunca llega el '1' de parada (sólo ceros).
     *    2 bytes = 16 ceros: z=16 y la lectura siguiente se pasa -> 0.
     * ------------------------------------------------------------------ */
    static const uint8_t zeros[2] = { 0x00, 0x00 };
    lg.n = 0;
    nvg_br_init(&b, zeros, sizeof zeros);
    b.trace = t_cb; b.tctx = &lg;
    v = nvg_ue(&b, "bad");
    assert(v == 0u);
    assert(b.err == 1);
    assert(b.pos == b.nbits);          /* nvg_bits_raw clava pos al final */
    assert(lg.n == 0);                 /* con error no se traza nada */

    /* ------------------------------------------------------------------
     * 6) Sufijo truncado: 00 80 = 00000000 1 0000000 (16 bits).
     *    z = 8, pos pasa a 9 y el sufijo de 8 bits (9..16) no cabe.
     *    OJO: nvg_ue_raw NO comprueba err tras leer el sufijo, así que
     *    devuelve basura (2^8 - 1) + 0 = 255 con err = 1 y pos = 16.
     * ------------------------------------------------------------------ */
    static const uint8_t trunc[2] = { 0x00, 0x80 };
    nvg_br_init(&b, trunc, sizeof trunc);
    v = nvg_ue(&b, "trunc");
    assert(v == 255u);                 /* valor basura, no 0 */
    assert(b.err == 1);
    assert(b.pos == 16);

    /* ------------------------------------------------------------------
     * 7) Más de 32 ceros de prefijo: al hacer ++z > 32 se sale con 0
     *    y pos = 33 (33 bits consumidos), sin tocar nbits.
     * ------------------------------------------------------------------ */
    static const uint8_t many[5] = { 0x00, 0x00, 0x00, 0x00, 0x00 };
    nvg_br_init(&b, many, sizeof many);
    v = nvg_ue(&b, "many");
    assert(v == 0u);
    assert(b.err == 1);
    assert(b.pos == 33);

    /* ------------------------------------------------------------------
     * 8) El error es pegajoso y no consume más bits.
     * ------------------------------------------------------------------ */
    pos_before = b.pos;
    v = nvg_ue(&b, "again1");
    assert(v == 0u && b.err == 1 && b.pos == pos_before);
    v = nvg_ue(&b, "again2");
    assert(v == 0u && b.err == 1 && b.pos == pos_before);

    /* ------------------------------------------------------------------
     * 9) Buffer vacío y lectura inmediatamente al final.
     * ------------------------------------------------------------------ */
    nvg_br_init(&b, NULL, 0);
    assert(b.nbits == 0);
    v = nvg_ue(&b, "empty");
    assert(v == 0u && b.err == 1 && b.pos == 0);

    static const uint8_t one[1] = { 0x80 };   /* 1000 0000 */
    nvg_br_init(&b, one, sizeof one);
    v = nvg_ue(&b, "first");
    assert(v == 0u && b.pos == 1 && !b.err);  /* '1' -> 0 */
    v = nvg_ue(&b, "second");                 /* 7 ceros y fin -> error */
    assert(v == 0u && b.err == 1 && b.pos == 8);

    printf("nvg_ue: todas las pruebas OK\n");
    return 0;
}
