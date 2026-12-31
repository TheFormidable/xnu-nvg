// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvga_rmc_enter (kernel/accel/kext/nvga_fam_rmc.c), escrita por Qwen4 */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/accel/kext/nvga_fam_rmc.c"

#include <assert.h>

/* El ancho real de `inflight` no importa para la prueba: se lee siempre
 * convertido a un entero ancho. */
static unsigned long long inflight_of(const struct nvga_rmc *s)
{
    return (unsigned long long) s->inflight;
}

/* Espera un resultado concreto de nvga_rmc_enter() y comprueba el contador:
 * si la entrada se acepta debe valer `want_inflight`; si se rechaza, el
 * contador no puede haberse tocado. */
static void expect_enter(struct nvga_rmc *s, int want, unsigned long long want_inflight)
{
    unsigned long long before = inflight_of(s);
    int got = nvga_rmc_enter(s);

    assert(got == want);
    assert(inflight_of(s) == want_inflight);
    if (want == 0)
        assert((unsigned long long) s->inflight == before);
}

int main(void)
{
    struct nvga_rmc s;
    struct nvga_rmc t;
    void *objs[NVGA_RMC_CARRIERS];
    unsigned long i;

    /* ---- caso normal: registro recién inicializado, sin carriers ---- */
    nvga_rmc_init(&s);
    assert(inflight_of(&s) == 0);

    expect_enter(&s, 1, 1);   /* 0 -> 1 */
    expect_enter(&s, 1, 2);   /* 1 -> 2 */
    expect_enter(&s, 1, 3);   /* 2 -> 3 */

    /* entrar no debe alterar ningún otro campo del estado */
    assert(s.count == 0);
    assert(s.next == 0);
    assert(s.sealed == 0);
    assert(s.closing == 0);

    /* ---- límite: 1000 entradas más, todas aceptadas ---- */
    for (i = 0; i < 1000; i++)
        expect_enter(&s, 1, 4 + i);          /* 3 + 1000 = 1003 */
    assert(inflight_of(&s) == 1003);

    /* ---- con la lista de carriers llena y el registro sellado, entrar
     *      sigue funcionando (enter no depende de count ni de sealed) ---- */
    for (i = 0; i < NVGA_RMC_CARRIERS; i++) {
        objs[i] = (void *) (uintptr_t) (i + 1);
        assert(nvga_rmc_add_carrier(&s, objs[i]) == 1);
    }
    assert(s.count == NVGA_RMC_CARRIERS);
    assert(nvga_rmc_add_carrier(&s, objs[0]) == 0);   /* lista ya llena */

    expect_enter(&s, 1, 1004);
    nvga_rmc_seal(&s);
    assert(s.sealed == 1);
    expect_enter(&s, 1, 1005);   /* sellado no bloquea la entrada */
    assert(s.count == NVGA_RMC_CARRIERS);
    assert(s.next == 0);         /* enter no consume turnos de round-robin */

    /* ---- error: en cierre se rechaza y el contador queda intacto ---- */
    s.closing = 1;
    expect_enter(&s, 0, 1005);
    expect_enter(&s, 0, 1005);   /* rechazar dos veces no acumula nada */

    /* ---- se abre de nuevo: vuelve a aceptar ---- */
    s.closing = 0;
    expect_enter(&s, 1, 1006);

    /* ---- caso límite: cierre desde el primer intento (nunca entró nadie) */
    nvga_rmc_init(&t);
    t.closing = 1;
    expect_enter(&t, 0, 0);
    t.closing = 0;
    expect_enter(&t, 1, 1);
    expect_enter(&t, 1, 2);

    /* el registro rechazante no ha contaminado al bueno */
    assert(inflight_of(&s) == 1006);
    assert(inflight_of(&t) == 2);

    return 0;
}
