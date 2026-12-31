// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de node_depth (metal/core/nvg_exec.c), escrita por Qwen4 */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/core/nvg_exec.c"

/* Test de node_depth() (metal/core/nvg_exec.c, allocator buddy).
 * Se compila justo despues del #include del .c, asi que node_depth() ya esta a la vista.
 *
 * Semantica: node_depth(n) cuenta los desplazamientos que llevan n + 1 hasta 1,
 * es decir  node_depth(n) == floor(log2(n + 1)) == (bits de n + 1) - 1.
 * El nivel d del arbol buddy ocupa los nodos [2^d - 1, 2^(d+1) - 1].
 *
 * Ojo con el maximo: para n < UINT32_MAX el valor maximo es 31 (n = 2^32 - 2 da
 * x = 2^32 - 1, que son 31 shifts hasta 1, no 32). Solo n = UINT32_MAX se sale
 * de la formula, porque n + 1 desborda a 0 y el bucle no gira.
 */
#include <assert.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

/* Referencia independiente: misma cuenta, pero en 64 bits para que n + 1 no desborde.
 * Solo es valida para n < UINT32_MAX (la funcion real si desborda ahi). */
static uint32_t depth_ref(uint32_t node)
{
    uint64_t x = (uint64_t)node + 1;
    uint32_t d = 0;
    while (x > 1) { x >>= 1; d++; }
    return d;
}

int main(void)
{
    /* ---- 1. casos normales, valores calculados a mano ---------------------- */
    static const struct { uint32_t node, depth; } cases[] = {
        { 0u,           0u },   /* raiz: x = 1, el bucle no gira ni una vez      */
        { 1u,           1u },   /* x = 2 -> 1 shift                              */
        { 2u,           1u },   /* x = 3 -> 1 shift                              */
        { 3u,           2u },   /* x = 4 -> 2 shifts                             */
        { 4u,           2u },   { 5u, 2u },   { 6u, 2u },
        { 7u,           3u },   /* x = 8 -> 3 shifts                             */
        { 8u,           3u },   { 9u, 3u },   { 12u, 3u },  { 14u, 3u },
        { 15u,          4u },   /* x = 16 -> 4 shifts                            */
        { 30u,          4u },   { 31u, 5u },  { 62u, 5u },  { 63u, 6u },
        { 100u,         6u },   { 126u, 6u }, /* 101 y 127 en [64,127]           */
        { 127u,         7u },   { 254u, 7u }, { 255u, 8u }, { 510u, 8u },
        { 511u,         9u },   { 1000u, 9u },{ 1022u, 9u },/* 1001 en [512,1023]*/
        { 1023u,       10u },   { 2046u, 10u },{ 2047u, 11u },{ 4094u, 11u },
        { 4095u,       12u },   { 5000u, 12u },{ 8190u, 12u },/* 5001 en [4096,8191]*/
        { 8191u,       13u },   { 16383u, 14u },{ 32767u, 15u },{ 65534u, 15u },
        { 65535u,      16u },   { 100000u, 16u },{ 131070u, 16u },/* 100001 en [65536,131071]*/
        { 131071u,     17u },   { 262142u, 17u },{ 262143u, 18u },{ 524286u, 18u },
        { 524287u,     19u },   { 524288u, 19u },{ 1000000u, 19u },{ 1048574u, 19u },
        { 1048575u,    20u },   { 1048576u, 20u },{ 2097150u, 20u },
        { 2097151u,    21u },   { 4194303u, 22u },{ 8388607u, 23u },
        { 16777215u,   24u },   { 33554431u, 25u },{ 67108863u, 26u },
        { 134217727u,  27u },   { 268435455u, 28u },{ 536870911u, 29u },
        { 1073741823u, 30u },   { 2147483646u, 30u },/* x = 2^31 - 1 -> 30 shifts */
        { 2147483647u, 31u },   /* x = 2^31      -> 31 shifts                     */
        { 2147483648u, 31u },   /* x = 2^31 + 1  -> 31 shifts                     */
        { 4294967293u, 31u },   /* x = 2^32 - 2  -> 31 shifts                     */
        { 4294967294u, 31u },   /* x = 2^32 - 1  -> 31 shifts: el maximo que no desborda */
    };
    for (size_t i = 0; i < sizeof cases / sizeof *cases; i++)
        assert(node_depth(cases[i].node) == cases[i].depth);

    /* ---- 2. limites: los dos extremos de cada nivel ------------------------ */
    for (uint32_t d = 1; d <= 31; d++) {
        uint64_t p = (uint64_t)1 << d;
        assert(node_depth((uint32_t)(p - 1)) == d);       /* primer nodo del nivel d   */
        assert(node_depth((uint32_t)p)       == d);       /* segundo nodo del nivel d  */
        assert(node_depth((uint32_t)(p - 2)) == d - 1);   /* ultimo del nivel d - 1    */
    }
    assert(node_depth(0) == 0);                            /* unico nodo de nivel 0    */
    assert(node_depth(1) == 1);
    assert(node_depth(UINT32_MAX - 1u) == 31);             /* 2^32 - 2 -> 31 shifts    */
    assert(node_depth(UINT32_MAX - 2u) == 31);             /* 2^32 - 3 -> 31 shifts    */

    /* ---- 3. desborde: node + 1 vale 0, el bucle no gira -------------------- */
    /* Es el unico caso donde la funcion no devuelve floor(log2(n + 1)): el
     * incremento se desborda a 0 y la condicion x > 1 es falsa desde el inicio. */
    assert(node_depth(UINT32_MAX) == 0);
    /* la referencia, en 64 bits, daria floor(log2(2^32 - 1)) = 31 */
    assert(depth_ref(UINT32_MAX - 1u) == 31);
    assert(node_depth(UINT32_MAX - 1u) == depth_ref(UINT32_MAX - 1u));

    /* ---- 4. barrido: coincide con la referencia y solo sube de uno en uno --- */
    {
        uint32_t prev = node_depth(0);
        for (uint32_t n = 1; n < (1u << 22); n++) {
            uint32_t d = node_depth(n);
            assert(d == depth_ref(n));
            assert(d == prev || d == prev + 1);           /* monotona, pasos de 1 */
            prev = d;
        }
        assert(prev == 22);                               /* 2^22 - 1 -> x = 2^22 -> 22 */
    }

    /* ---- 5. uso real: el arbol buddy del archivo --------------------------- */
    assert(BUDDY_NODES == ((1u << (BUDDY_LEVELS + 1)) - 1u));
    assert(node_depth(0) == 0);                            /* la raiz               */
    assert(node_depth(BUDDY_NODES) == BUDDY_LEVELS + 1);   /* 524287 -> 19          */
    assert(node_depth(BUDDY_NODES - 1u) == BUDDY_LEVELS);  /* 524286 -> 18          */

    printf("node_depth: ok\n");
    return 0;
}

