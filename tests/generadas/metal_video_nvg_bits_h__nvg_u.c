// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_u (metal/video/nvg_bits.h), escrita por Qwen4 */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/video/nvg_bits.h"

/* Prueba de nvg_u()  (metal/video/nvg_bits.h)
 * Se compila justo después del #include del header: no se redefine nada.
 * Patrones usados (valores calculados a mano):
 *   d1 = A5 3C FF -> 10100101 00111100 11111111
 *   d2 = DE AD BE EF
 */
#include <assert.h>
#include <string.h>

#define TMAX    8
#define NAMECAP 32   /* capacidad del nombre guardado por el ayudante */

typedef struct {
    char    name[TMAX][NAMECAP];
    int64_t val[TMAX];
    int     bits[TMAX];
    int     n;          /* nº total de llamadas, aunque se desborden las ranuras */
} tctx;

static void t_rec(void *ctx, const char *nm, int64_t v, int bits)
{
    tctx *t = (tctx *)ctx;
    if (t->n < TMAX) {
        snprintf(t->name[t->n], NAMECAP, "%s", nm ? nm : "");
        t->val[t->n]  = v;
        t->bits[t->n] = bits;
    }
    t->n++;
}

int main(void)
{
    static const uint8_t d1[3] = { 0xA5, 0x3C, 0xFF }; /* 10100101 00111100 11111111 */
    static const uint8_t d2[4] = { 0xDE, 0xAD, 0xBE, 0xEF };
    nvg_br b;
    tctx   t;
    uint32_t v;
    int i;

    /* ---------- 1. casos normales, sin traza ---------- */
    nvg_br_init(&b, d1, sizeof d1);
    assert(b.d == d1 && b.nbits == 24 && b.pos == 0 && b.err == 0);
    assert(b.trace == NULL && b.tctx == NULL && b.nm[0] == 0);

    v = nvg_u(&b, "a", 4);  assert(v == 0x0A && b.pos == 4  && b.err == 0); /* 1010      */
    v = nvg_u(&b, "b", 4);  assert(v == 0x05 && b.pos == 8  && b.err == 0); /* 0101      */
    v = nvg_u(&b, "c", 8);  assert(v == 0x3C && b.pos == 16 && b.err == 0); /* 00111100  */
    v = nvg_u(&b, "d", 3);  assert(v == 0x07 && b.pos == 19 && b.err == 0); /* 111       */
    v = nvg_u(&b, "e", 1);  assert(v == 0x01 && b.pos == 20 && b.err == 0); /* 1         */

    /* ---------- 2. agotar el buffer exactamente ---------- */
    nvg_br_init(&b, d1, sizeof d1);
    v = nvg_u(&b, "hi", 16); assert(v == 0xA53Cu && b.pos == 16 && b.err == 0); /* 1010 0101 0011 1100 */
    v = nvg_u(&b, "lo", 8);  assert(v == 0xFFu   && b.pos == 24 && b.err == 0); /* 11111111 */
    /* ya no queda ni un bit: lectura de 1 bit -> error */
    v = nvg_u(&b, "eof", 1); assert(v == 0 && b.err == 1 && b.pos == 24);
    /* tras el error no se lee nada más y pos se queda al final */
    v = nvg_u(&b, "mas", 4); assert(v == 0 && b.err == 1 && b.pos == 24);

    /* ---------- 3. bit a bit (0xA5 = 10100101) ---------- */
    nvg_br_init(&b, d1, sizeof d1);
    {
        static const int esp[8] = { 1, 0, 1, 0, 0, 1, 0, 1 };
        for (i = 0; i < 8; i++) {
            v = nvg_u(&b, "bit", 1);
            assert(v == esp[i] && b.err == 0);
        }
        assert(b.pos == 8);
    }

    /* ---------- 4. n = 0 no consume bits ni marca error ---------- */
    nvg_br_init(&b, d1, sizeof d1);
    v = nvg_u(&b, "cero", 0);  assert(v == 0 && b.pos == 0 && b.err == 0);
    v = nvg_u(&b, "a", 8);     assert(v == 0xA5 && b.pos == 8 && b.err == 0);
    v = nvg_u(&b, "cero2", 0); assert(v == 0 && b.pos == 8 && b.err == 0);
    /* n = 0 también vale con el cursor al final (no desreferencia) */
    nvg_br_init(&b, d1, sizeof d1);
    b.pos = 24;
    v = nvg_u(&b, "cero3", 0); assert(v == 0 && b.pos == 24 && b.err == 0);

    /* ---------- 5. límite superior: n = 32 exactos ---------- */
    nvg_br_init(&b, d2, sizeof d2);
    v = nvg_u(&b, "w", 32); assert(v == 0xDEADBEEFu && b.pos == 32 && b.err == 0);
    v = nvg_u(&b, "x", 1);  assert(v == 0 && b.err == 1 && b.pos == 32);

    /* ---------- 6. n fuera de rango ---------- */
    nvg_br_init(&b, d2, sizeof d2);
    v = nvg_u(&b, "too_big", 33);     assert(v == 0 && b.err == 1 && b.pos == 32);

    nvg_br_init(&b, d2, sizeof d2);
    v = nvg_u(&b, "neg", -1);         assert(v == 0 && b.err == 1 && b.pos == 32);

    nvg_br_init(&b, d2, sizeof d2);
    v = nvg_u(&b, "neg_grande", -32); assert(v == 0 && b.err == 1 && b.pos == 32);

    /* ---------- 7. lecturas que no empiezan en frontera de byte ---------- */
    /* 20 bits = 1010 0101 0011 1100 1111 -> 0xA53CF (¡5 dígitos hex!) */
    nvg_br_init(&b, d1, sizeof d1);
    v = nvg_u(&b, "p20", 20); assert(v == 0xA53CFu && b.pos == 20 && b.err == 0);
    v = nvg_u(&b, "p4", 4);   assert(v == 0x0Fu   && b.pos == 24 && b.err == 0); /* 1111 */

    /* 23 bits = 10100101 00111100 1111111 -> con cero a la izquierda 0x529E7F */
    nvg_br_init(&b, d1, sizeof d1);
    v = nvg_u(&b, "p23", 23); assert(v == 0x529E7Fu && b.pos == 23 && b.err == 0);
    v = nvg_u(&b, "p1", 1);   assert(v == 0x1u && b.pos == 24 && b.err == 0);

    /* 32 bits pedidos con solo 24 disponibles */
    nvg_br_init(&b, d1, sizeof d1);
    v = nvg_u(&b, "p32", 32); assert(v == 0 && b.err == 1 && b.pos == 24);

    /* quedan 1 bit disponible y se piden 2 */
    nvg_br_init(&b, d1, sizeof d1);
    v = nvg_u(&b, "p23b", 23); assert(v == 0x529E7Fu && b.err == 0);
    v = nvg_u(&b, "p2", 2);    assert(v == 0 && b.err == 1 && b.pos == 24);

    /* ---------- 8. buffer vacío / NULL: no debe desreferenciar ---------- */
    nvg_br_init(&b, NULL, 0);
    v = nvg_u(&b, "vacio", 1);  assert(v == 0 && b.err == 1 && b.pos == 0);
    v = nvg_u(&b, "vacio0", 0); assert(v == 0 && b.pos == 0); /* n=0 no toca memoria */

    /* ---------- 9. traza: un registro por elemento ---------- */
    memset(&t, 0, sizeof t);
    nvg_br_init(&b, d1, sizeof d1);
    b.trace = t_rec;
    b.tctx  = &t;

    v = nvg_u(&b, "first", 4);   assert(v == 0xA   && b.err == 0); /* 1010          */
    v = nvg_u(&b, "second", 12); assert(v == 0x53C && b.err == 0); /* 010100111100  */
    v = nvg_u(&b, "zero", 0);    assert(v == 0     && b.err == 0);
    v = nvg_u(&b, "last", 8);    assert(v == 0xFF  && b.err == 0); /* 11111111      */
    assert(b.pos == 24 && b.err == 0);

    assert(t.n == 4);
    assert(strcmp(t.name[0], "first")  == 0 && t.val[0] == 0xA   && t.bits[0] == 4);
    assert(strcmp(t.name[1], "second") == 0 && t.val[1] == 0x53C && t.bits[1] == 12);
    assert(strcmp(t.name[2], "zero")   == 0 && t.val[2] == 0     && t.bits[2] == 0);
    assert(strcmp(t.name[3], "last")   == 0 && t.val[3] == 0xFF  && t.bits[3] == 8);

    /* en error NO se emite ningún registro (aunque la traza esté activa) */
    v = nvg_u(&b, "overflow", 9);
    assert(v == 0 && b.err == 1 && b.pos == 24);
    assert(t.n == 4);
    /* y err queda "pegado": las lecturas posteriores tampoco traza */
    v = nvg_u(&b, "mas", 0);
    assert(v == 0 && b.pos == 24 && t.n == 4);

    /* ---------- 10. traza con 32 bits y nombres largos ---------- */
    memset(&t, 0, sizeof t);
    nvg_br_init(&b, d2, sizeof d2);
    b.trace = t_rec;
    b.tctx  = &t;
    v = nvg_u(&b, "word32", 32);
    assert(v == 0xDEADBEEFu && b.err == 0 && b.pos == 32);
    assert(t.n == 1 && strcmp(t.name[0], "word32") == 0);
    assert(t.val[0] == (int64_t)0xDEADBEEF && t.bits[0] == 32);

    /* nombre que cabe + nombre que se trunca a NAMECAP-1 caracteres */
    memset(&t, 0, sizeof t);
    nvg_br_init(&b, d1, sizeof d1);
    b.trace = t_rec;
    b.tctx  = &t;
    v = nvg_u(&b, "slice_type", 3);   /* 101 = 5 */
    assert(v == 5 && b.err == 0 && t.n == 1);
    assert(strcmp(t.name[0], "slice_type") == 0 && t.val[0] == 5 && t.bits[0] == 3);
    /* siguientes 5 bits de 0xA5: 00101 = 5 */
    v = nvg_u(&b, "0123456789012345678901234567890123456789", 5);
    assert(v == 5 && b.err == 0 && t.n == 2);
    assert(strlen(t.name[1]) == NAMECAP - 1);
    assert(strcmp(t.name[1], "0123456789012345678901234567890") == 0);

    /* ---------- 11. la traza no desborda el arreglo de ranuras ---------- */
    memset(&t, 0, sizeof t);
    nvg_br_init(&b, d1, sizeof d1);
    b.trace = t_rec;
    b.tctx  = &t;
    for (i = 0; i < 24; i++) {
        v = nvg_u(&b, "bit", 1);
        assert(v == (uint32_t)((d1[i >> 3] >> (7 - (i & 7))) & 1u) && b.err == 0);
    }
    assert(t.n == 24);   /* se cuentan todas... */
    assert(b.pos == 24);

    /* ---------- 12. desactivar la traza a mitad de parseo ---------- */
    memset(&t, 0, sizeof t);
    nvg_br_init(&b, d1, sizeof d1);
    b.trace = t_rec;
    b.tctx  = &t;
    v = nvg_u(&b, "uno", 8);  assert(v == 0xA5 && t.n == 1);
    b.trace = NULL;
    v = nvg_u(&b, "dos", 8);  assert(v == 0x3C && t.n == 1 && b.err == 0);
    assert(b.pos == 16);

    return 0;
}
