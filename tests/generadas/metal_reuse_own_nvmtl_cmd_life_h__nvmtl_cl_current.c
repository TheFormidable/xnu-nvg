// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvmtl_cl_current (metal/reuse-own/nvmtl_cmd_life.h), escrita por Qwen4 */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/reuse-own/nvmtl_cmd_life.h"

/* tools/test_cmd_life.c -- prueba de nvmtl_cl_current (metal/reuse-own/nvmtl_cmd_life.h)
   Se compila justo después del #include del encabezado: nvmtl_cl_state, nvmtl_cl_tag
   y nvmtl_cl_current ya son visibles. Aquí sólo se escribe main() y ayudantes. */

#include <assert.h>
#include <stdint.h>
#include <string.h>

/* estado enteramente a cero: front = 0, n = 0, open[] = {0,...} */
static nvmtl_cl_state fresh(void)
{
    nvmtl_cl_state s;
    memset(&s, 0, sizeof s);
    return s;
}

/* imita lo que hace el plugin al abrir un command buffer: pide la cohorte
   corriente y cuenta uno en su ranura (current % NVMTL_CL_COHORTS) */
static uint64_t begin_cb(nvmtl_cl_state *s)
{
    uint64_t c = nvmtl_cl_current(s);
    s->open[c % NVMTL_CL_COHORTS] += 1u;
    s->begun += 1u;
    return c;
}

int main(void)
{
    nvmtl_cl_state s;
    uint64_t f, c;
    uint32_t k;

    /* --- 1. estado en cero: la primera llamada abre la cohorte 0 -----------------
       front = 0, n = 0  ->  n := 1, open[0 % 64] := 0, devuelve 0 + 1 - 1 = 0 */
    s = fresh();
    assert(nvmtl_cl_current(&s) == 0u);
    assert(s.n == 1u);
    assert(s.front == 0u);
    assert(s.open[0] == 0u);

    /* current no cuenta command buffers: begun sigue a 0 */
    s = fresh();
    s.begun = 0u;
    assert(nvmtl_cl_current(&s) == 0u);
    assert(s.begun == 0u);

    /* --- 2. llamadas repetidas: idempotente y sin efectos sobre el resto --------
       con n = 1 la rama de apertura no se vuelve a entrar: open[0] no se reinyecta */
    s = fresh();
    assert(nvmtl_cl_current(&s) == 0u);
    s.begun = 3u; s.submitted = 7u; s.own = 2u; s.rode = 1u; s.dropped = 0u;
    s.uncounted = 0u; s.strays = 0u; s.merged = 0u; s.forced = 0u;
    s.open[0] = 3u;
    assert(nvmtl_cl_current(&s) == 0u);      /* 0 + 1 - 1 */
    assert(nvmtl_cl_current(&s) == 0u);
    assert(s.n == 1u && s.front == 0u);
    assert(s.open[0] == 3u);                 /* la ranura NO se limpia otra vez */
    assert(s.begun == 3u && s.submitted == 7u && s.own == 2u && s.rode == 1u);
    assert(s.dropped == 0u && s.uncounted == 0u && s.strays == 0u);
    assert(s.merged == 0u && s.forced == 0u);

    /* --- 3. front != 0 con n == 0: la ranura que se limpia es front % 64 --------
       100 % 64 == 36 (64 + 36 = 100); devuelve 100 + 1 - 1 = 100 */
    s = fresh();
    s.front = 100u;
    s.open[0] = 11u; s.open[36] = 22u; s.open[63] = 33u;
    assert(nvmtl_cl_current(&s) == 100u);
    assert(s.n == 1u);
    assert(s.open[36] == 0u);                /* sólo se limpia la suya */
    assert(s.open[0] == 11u && s.open[63] == 33u);

    /* --- 4. ranura reutilizada tras dar la vuelta al anillo ---------------------
       front = 64, n = 0 -> current = 64, ranura 64 % 64 = 0: debe quedar a 0 */
    s = fresh();
    s.front = 64u;
    s.open[0] = 5u;                          /* basura de la cohorte 0 */
    assert(nvmtl_cl_current(&s) == 64u);
    assert(s.n == 1u);
    assert(s.open[0] == 0u);

    /* --- 5. n > 1: current = front + n - 1, sin tocar nada ----------------------
       62 + 3 - 1 = 64 */
    s = fresh();
    s.front = 62u; s.n = 3u;
    s.open[0] = 1u; s.open[1] = 2u; s.open[2] = 3u;
    assert(nvmtl_cl_current(&s) == 64u);
    assert(s.front == 62u && s.n == 3u);
    assert(s.open[0] == 1u && s.open[1] == 2u && s.open[2] == 3u);

    /* --- 6. n == 1 con varios fronts -------------------------------------------- */
    s = fresh();
    s.n = 1u;
    s.front = 0u;       assert(nvmtl_cl_current(&s) == 0u);
    s.front = 63u;      assert(nvmtl_cl_current(&s) == 63u);
    s.front = 64u;      assert(nvmtl_cl_current(&s) == 64u);
    s.front = 127u;     assert(nvmtl_cl_current(&s) == 127u);
    s.front = 1000000u; assert(nvmtl_cl_current(&s) == 1000000u);

    /* --- 7. anillo lleno: n == NVMTL_CL_COHORTS == 64 ---------------------------
       0 + 64 - 1 = 63 ; 1 + 64 - 1 = 64 ; 5000 + 64 - 1 = 5063 */
    s = fresh();
    s.front = 0u;    s.n = NVMTL_CL_COHORTS; assert(nvmtl_cl_current(&s) == 63u);
    s.front = 1u;    s.n = NVMTL_CL_COHORTS; assert(nvmtl_cl_current(&s) == 64u);
    s.front = 5000u; s.n = NVMTL_CL_COHORTS; assert(nvmtl_cl_current(&s) == 5063u);

    /* --- 8. uso del plugin: begins sobre la cohorte corriente ------------------- */
    s = fresh();
    assert(begin_cb(&s) == 0u);
    assert(begin_cb(&s) == 0u);
    assert(begin_cb(&s) == 0u);
    assert(s.open[0] == 3u && s.begun == 3u);

    /* una muerte cierra la 0 y abre la 1: front = 1, n = 2 -> 1 + 2 - 1 = 2 */
    s.front = 1u; s.n = 2u; s.open[1] = 0u;
    assert(nvmtl_cl_current(&s) == 2u);
    assert(begin_cb(&s) == 2u);
    assert(s.open[2] == 1u && s.open[0] == 3u && s.open[1] == 0u);
    assert(s.begun == 4u);

    /* otra muerte: front = 2, n = 3 -> 2 + 3 - 1 = 4 */
    s.front = 2u; s.n = 3u; s.open[4 % NVMTL_CL_COHORTS] = 0u;
    assert(nvmtl_cl_current(&s) == 4u);
    assert(begin_cb(&s) == 4u);
    assert(s.open[4] == 1u);

    /* --- 9. estado rezeroado (pérdida de dispositivo): vuelve a abrir la 0 ------ */
    s = fresh();
    (void)begin_cb(&s);
    s.front = 5u; s.n = 6u;
    assert(nvmtl_cl_current(&s) == 10u);     /* 5 + 6 - 1 */
    s = fresh();                             /* todo a cero, como tras la pérdida */
    assert(nvmtl_cl_current(&s) == 0u);
    assert(s.n == 1u && s.front == 0u && s.open[0] == 0u);

    /* --- 10. límites del rango de 64 bits, sin desbordar ------------------------
       (2^64 - 3) + 3 - 1 = 2^64 - 1 = UINT64_MAX
       (2^64 - 2) + 2 - 1 = 2^64 - 1 = UINT64_MAX */
    s = fresh();
    s.front = UINT64_MAX - 2u; s.n = 3u;
    assert(nvmtl_cl_current(&s) == UINT64_MAX);
    s = fresh();
    s.front = UINT64_MAX - 1u; s.n = 2u;
    assert(nvmtl_cl_current(&s) == UINT64_MAX);

    /* n = 0 con front en el máximo: la rama de apertura pone n = 1 y limpia la
       ranura front % 64; luego devuelve front + 1 - 1.
       En aritmética de 64 bits (2^64 - 1) + 1 - 1 = 2^64 - 1 (el +1 desborda a 0
       y el -1 lo vuelve a traer): el valor devuelto es front mismo, UINT64_MAX.
       Ranura: (2^64 - 1) % 64 == 63, porque 64 * 288230376151711743 = 2^64 - 64. */
    s = fresh();
    s.front = UINT64_MAX;
    s.open[63] = 9u; s.open[0] = 4u;
    assert(nvmtl_cl_current(&s) == UINT64_MAX);
    assert(s.n == 1u);
    assert(s.open[63] == 0u);
    assert(s.open[0] == 4u);

    /* --- 11. barrido de invariantes: current == front + n - 1 y su ranura es
       current % 64; front y n nunca se modifican -------------------------------- */
    for (f = 0; f < 200; f += 7) {
        for (k = 1; k <= NVMTL_CL_COHORTS; k++) {
            s = fresh();
            s.front = f; s.n = k;
            c = nvmtl_cl_current(&s);
            assert(c == f + (uint64_t)k - 1u);
            assert(c % NVMTL_CL_COHORTS == (f + (uint64_t)k - 1u) % NVMTL_CL_COHORTS);
            assert(s.front == f && s.n == k);
        }
    }

    return 0;
}
