// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de block_ok (kernel/audio/src/nvgau_core.c), escrita por Qwen4 */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/audio/src/nvgau_core.c"

/* Test de block_ok(): suma los 128 primeros bytes y devuelve 1 si el
 * byte bajo de la suma es 0. Se compila tras #include "nvgau_core.c". */

static void fill(uint8_t *b, unsigned n, unsigned v)
{
    for (unsigned i = 0; i < n; i++)
        b[i] = (uint8_t)v;
}

int main(void)
{
    uint8_t b[160];

    /* --- caso normal: todo ceros, suma = 0 --- */
    memset(b, 0, sizeof b);
    assert(block_ok(b) == 1);

    /* --- 128 x 0x01 = 128 -> byte bajo 0x80 --- */
    fill(b, 128, 0x01);
    assert(block_ok(b) == 0);

    /* --- 128 x 0x02 = 256 -> byte bajo 0x00 --- */
    fill(b, 128, 0x02);
    assert(block_ok(b) == 1);

    /* --- 128 x 0x04 = 512 = 2*256 -> byte bajo 0x00 --- */
    fill(b, 128, 0x04);
    assert(block_ok(b) == 1);

    /* --- 128 x 0x80 = 16384 = 64*256 -> byte bajo 0x00 --- */
    fill(b, 128, 0x80);
    assert(block_ok(b) == 1);

    /* --- 128 x 0xff = 32640; 32640 - 127*256 = 128 -> byte bajo 0x80 --- */
    fill(b, 128, 0xff);
    assert(block_ok(b) == 0);

    /* --- 127 x 0xff + 0x7f = 32385 + 127 = 32512 = 127*256 --- */
    fill(b, 127, 0xff);
    b[127] = 0x7f;
    assert(block_ok(b) == 1);

    /* --- un solo bit encendido en el primer byte --- */
    memset(b, 0, sizeof b);
    b[0] = 0x01;
    assert(block_ok(b) == 0);

    /* --- un solo bit encendido en el ULTIMO byte contado (indice 127) --- */
    memset(b, 0, sizeof b);
    b[127] = 0x01;
    assert(block_ok(b) == 0);

    /* --- 0xff + 0x01 = 0x100 -> byte bajo 0x00 --- */
    memset(b, 0, sizeof b);
    b[0] = 0xff;
    b[1] = 0x01;
    assert(block_ok(b) == 1);

    /* --- 127 x 0x01 + 0x81 = 127 + 129 = 256 --- */
    memset(b, 0, sizeof b);
    fill(b, 127, 0x01);
    b[127] = 0x81;
    assert(block_ok(b) == 1);

    /* --- lo mismo pero con 0x80: 127 + 128 = 255 -> falla --- */
    memset(b, 0, sizeof b);
    fill(b, 127, 0x01);
    b[127] = 0x80;
    assert(block_ok(b) == 0);

    /* --- 128 x 0x02 con b[0] = 0x03: 255 + 2 = 257 -> byte bajo 0x01 --- */
    fill(b, 128, 0x02);
    b[0] = 0x03;
    assert(block_ok(b) == 0);

    /* --- alternancia 0x01/0x00: 64 unos -> suma 64 --- */
    memset(b, 0, sizeof b);
    for (unsigned i = 0; i < 128; i += 2)
        b[i] = 0x01;
    assert(block_ok(b) == 0);

    /* --- limite superior: los bytes desde el indice 128 NO se leen --- */
    memset(b, 0, sizeof b);
    fill(b, 128, 0x02);          /* suma 256 -> ok */
    b[128] = 0xff;
    b[129] = 0xff;
    b[159] = 0xff;
    assert(block_ok(b) == 1);

    /* --- y tampoco arreglan un bloque malo --- */
    memset(b, 0, sizeof b);
    fill(b, 127, 0x01);          /* suma 127 -> ko */
    b[128] = 0xff;               /* ignorado */
    assert(block_ok(b) == 0);

    /* --- buffer de exactamente 128 bytes, sin colchon --- */
    {
        uint8_t c[128];
        fill(c, 128, 0x02);
        assert(block_ok(c) == 1);
        c[63] = 0x03;            /* suma 257 */
        assert(block_ok(c) == 0);
        c[63] = 0x02;
        assert(block_ok(c) == 1);
    }

    return 0;
}
