// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_io_take (native/io_trace.h), escrita por Qwen4 */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/io_trace.h"

#include <assert.h>
#include <stdlib.h>

/* Reutilizamos el propio macro del cabecera para poder fijar el presupuesto
   desde el entorno, sin copiar ninguna función ni tipo del proyecto. */
NVG_IO_ENABLE(nvg_test_set_budget)

/* Fijar el presupuesto directamente (para casos de frontera). */
static void set_budget(unsigned v){ atomic_store(&nvg_io_budget, v); }

/* Consume hasta agotar el presupuesto y devuelve cuántos "take" dieron éxito. */
static int drain(void){
    int ok = 0;
    while (nvg_io_take() != 0) ok++;
    return ok;
}

int main(void){

    /* ---------- 1. Caso normal: presupuesto por defecto = 512 ---------- */
    unsetenv("NVG_VM_TRACE");
    nvg_test_set_budget();
    assert(atomic_load(&nvg_io_budget) == 512u);

    assert(nvg_io_take() == 1);                 /* el 1º take consume una ficha */
    assert(atomic_load(&nvg_io_budget) == 511u);/* 512 - 1 = 511 */
    assert(drain() == 511);                     /* quedan exactamente 511 */
    assert(atomic_load(&nvg_io_budget) == 0u);

    /* ---------- 2. Límite: agotado devuelve 0 y NO se desborda ---------- */
    assert(nvg_io_take() == 0);                 /* presupuesto 0 -> fallo */
    assert(atomic_load(&nvg_io_budget) == 0u);  /* no envuelve a 4294967295 */
    assert(nvg_io_take() == 0);
    assert(atomic_load(&nvg_io_budget) == 0u);

    /* ---------- 3. Modo diagnóstico: NVG_VM_TRACE=1 -> 65536 ---------- */
    setenv("NVG_VM_TRACE", "1", 1);
    nvg_test_set_budget();
    assert(atomic_load(&nvg_io_budget) == 65536u);

    assert(nvg_io_take() == 1);
    assert(atomic_load(&nvg_io_budget) == 65535u);   /* 65536 - 1 */
    assert(drain() == 65535);
    assert(atomic_load(&nvg_io_budget) == 0u);
    assert(nvg_io_take() == 0);

    /* ---------- 4. Errores / valores raros del entorno ---------- */
    /* "0" no activa el modo traza -> 512 */
    setenv("NVG_VM_TRACE", "0", 1);
    nvg_test_set_budget();
    assert(atomic_load(&nvg_io_budget) == 512u);

    /* cadena vacía -> 512 */
    setenv("NVG_VM_TRACE", "", 1);
    nvg_test_set_budget();
    assert(atomic_load(&nvg_io_budget) == 512u);

    /* "2" no empieza por '1' -> 512 */
    setenv("NVG_VM_TRACE", "2", 1);
    nvg_test_set_budget();
    assert(atomic_load(&nvg_io_budget) == 512u);

    /* " 1" empieza por espacio -> 512 */
    setenv("NVG_VM_TRACE", " 1", 1);
    nvg_test_set_budget();
    assert(atomic_load(&nvg_io_budget) == 512u);

    /* "10" empieza por '1' -> 65536 */
    setenv("NVG_VM_TRACE", "10", 1);
    nvg_test_set_budget();
    assert(atomic_load(&nvg_io_budget) == 65536u);

    unsetenv("NVG_VM_TRACE");

    /* ---------- 5. Fronteras con presupuesto manual ---------- */
    set_budget(0u);
    assert(nvg_io_take() == 0);
    assert(atomic_load(&nvg_io_budget) == 0u);

    set_budget(1u);
    assert(nvg_io_take() == 1);                 /* última ficha: sí vale */
    assert(atomic_load(&nvg_io_budget) == 0u);
    assert(nvg_io_take() == 0);                 /* y ya no hay más */
    assert(atomic_load(&nvg_io_budget) == 0u);

    set_budget(2u);
    assert(nvg_io_take() == 1);                 /* 2 -> 1 */
    assert(atomic_load(&nvg_io_budget) == 1u);
    assert(nvg_io_take() == 1);                 /* 1 -> 0 */
    assert(atomic_load(&nvg_io_budget) == 0u);
    assert(nvg_io_take() == 0);                 /* 0 -> 0 */

    /* Consumo parcial: 10 fichas, 4 take con éxito -> quedan 6 */
    set_budget(10u);
    assert(nvg_io_take() == 1);
    assert(nvg_io_take() == 1);
    assert(nvg_io_take() == 1);
    assert(nvg_io_take() == 1);
    assert(atomic_load(&nvg_io_budget) == 6u);  /* 10 - 4 = 6 */
    assert(drain() == 6);
    assert(atomic_load(&nvg_io_budget) == 0u);

    /* ---------- 6. Límite superior: no hay desbordamiento ---------- */
    set_budget(4294967295u);                    /* UINT_MAX */
    assert(nvg_io_take() == 1);
    assert(atomic_load(&nvg_io_budget) == 4294967294u); /* UINT_MAX - 1 */
    assert(drain() == 4294967294u);
    assert(atomic_load(&nvg_io_budget) == 0u);

    /* ---------- 7. Invariante: éxitos == presupuesto inicial ---------- */
    {
        const unsigned casos[] = {1u, 2u, 5u, 17u, 512u, 65536u};
        for (size_t i = 0; i < sizeof(casos)/sizeof(casos[0]); i++){
            set_budget(casos[i]);
            assert(drain() == (int)casos[i]);
            assert(atomic_load(&nvg_io_budget) == 0u);
            assert(nvg_io_take() == 0);         /* ya agotado */
        }
    }

    /* ---------- 8. El retorno siempre es 0 o 1 ---------- */
    set_budget(3u);
    for (int i = 0; i < 5; i++){
        int r = nvg_io_take();
        assert(r == 0 || r == 1);
    }
    assert(atomic_load(&nvg_io_budget) == 0u);  /* 3 éxitos y 2 fallos */

    return 0;
}
