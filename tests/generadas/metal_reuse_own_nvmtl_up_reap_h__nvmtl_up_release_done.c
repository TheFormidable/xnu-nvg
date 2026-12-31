// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvmtl_up_release_done (metal/reuse-own/nvmtl_up_reap.h), escrita por Qwen4 */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/reuse-own/nvmtl_up_reap.h"

/* t.c: se compila justo después del #include de metal/reuse-own/nvmtl_up_reap.h */

#include <assert.h>

/*
 * nvmtl_up_release_done() es puro: deja el cuerpo en NULL y sólo marca RELEASED
 * cuando el encabezado NO es huérfano (si un take lo reclamó, el liberador lo
 * freea y devuelve 1).  Se ejercita dentro de los flujos reales del barrido
 * (sweep_collect + claim), con los conteos calculados a mano.
 *
 * Ojo: el contador de sondeos que ve el barrido es su propia variable local; el
 * ctx sólo lo que recibe el sondeo.  Aquí cada sondeo cuenta en *ctx y main
 * comprueba ese contador, por eso TODOS los sondeos incrementan su ctx.
 */

static int nvmtl_up_test_body[8];
#define NVMTL_UP_TEST_BODY(i) ((void *)&nvmtl_up_test_body[i])

/* cuerpos 0, 1 y 2 ya corrieron; el resto siguen en vuelo */
static int nvmtl_up_test_probe_run(void *ctx, void *body)
{
    (*(unsigned *)ctx)++;
    if (body == NVMTL_UP_TEST_BODY(0) || body == NVMTL_UP_TEST_BODY(1) ||
        body == NVMTL_UP_TEST_BODY(2)) return NVMTL_UP_PROBE_RAN;
    return NVMTL_UP_PROBE_PENDING;
}

/* el cuerpo 5 se perdió (la reconstrucción de canal soltó su copia); 6 y 7 corrieron */
static int nvmtl_up_test_probe_drop(void *ctx, void *body)
{
    (*(unsigned *)ctx)++;
    if (body == NVMTL_UP_TEST_BODY(5)) return NVMTL_UP_PROBE_DROPPED;
    return NVMTL_UP_PROBE_RAN;
}

/* todos perdidos: sólo puede acotarlos el límite de 2 * max sondeos */
static int nvmtl_up_test_probe_all_drop(void *ctx, void *body)
{
    (void)body;
    (*(unsigned *)ctx)++;
    return NVMTL_UP_PROBE_DROPPED;
}

int main(void)
{
    nvmtl_up_rec r;
    nvmtl_up_fifo f = { 0 };
    nvmtl_up_rec *out[16];
    unsigned i, k, polls;

    /* ---------- 1. caso normal: registro vivo, ningún take lo reclamó ---------- */
    nvmtl_up_rec_init(&r, NVMTL_UP_TEST_BODY(0));
    assert(r.st == NVMTL_UP_LIVE);
    assert(r.orphan == 0 && r.linked == 0);
    assert(r.body == NVMTL_UP_TEST_BODY(0));

    assert(nvmtl_up_release_done(&r) == 0);   /* el encabezado se queda en la imagen */
    assert(r.body == 0);
    assert(r.st == NVMTL_UP_RELEASED);
    assert(r.orphan == 0);
    assert(r.prev == 0 && r.next == 0 && r.linked == 0);

    /* ---------- 2. reclamado por un take (BUSY + orphan): lo libera el llamante ---------- */
    nvmtl_up_rec_init(&r, NVMTL_UP_TEST_BODY(1));
    r.st = NVMTL_UP_BUSY;
    r.orphan = 1;
    assert(nvmtl_up_release_done(&r) == 1);
    assert(r.body == 0);
    assert(r.st == NVMTL_UP_BUSY);            /* el estado no se pisa */

    /* ---------- 3. orphan manda sobre cualquier estado ---------- */
    nvmtl_up_rec_init(&r, NVMTL_UP_TEST_BODY(2));
    r.orphan = 1;
    assert(r.st == NVMTL_UP_LIVE);
    assert(nvmtl_up_release_done(&r) == 1);
    assert(r.st == NVMTL_UP_LIVE && r.body == 0);

    nvmtl_up_rec_init(&r, NVMTL_UP_TEST_BODY(3));
    r.st = NVMTL_UP_RELEASED;
    r.orphan = 1;
    assert(nvmtl_up_release_done(&r) == 1);
    assert(r.st == NVMTL_UP_RELEASED && r.body == 0);

    /* ---------- 4. cuerpo ya NULL y doble llamada: sin orphan siempre 0 ---------- */
    nvmtl_up_rec_init(&r, 0);
    assert(nvmtl_up_release_done(&r) == 0);
    assert(r.body == 0 && r.st == NVMTL_UP_RELEASED);
    assert(nvmtl_up_release_done(&r) == 0);
    assert(r.body == 0 && r.st == NVMTL_UP_RELEASED);

    /* ---------- 5. barrido real: claim + release_done ---------- */
    {
        nvmtl_up_rec rec[5];
        for (i = 0; i < 5; i++) nvmtl_up_rec_init(&rec[i], NVMTL_UP_TEST_BODY(i));
        for (i = 0; i < 5; i++) nvmtl_up_fifo_push(&f, &rec[i]);
        assert(f.n == 5 && f.head == &rec[0] && f.tail == &rec[4]);

        polls = 0;
        k = nvmtl_up_sweep_collect(&f, NVMTL_UP_SWEEP_MAX, nvmtl_up_test_probe_run, &polls, out);
        assert(polls == 4);                   /* 3 que corrieron + 1 en vuelo que corta */
        assert(k == 3);
        assert(out[0] == &rec[0] && out[1] == &rec[1] && out[2] == &rec[2]);
        assert(f.n == 2 && f.head == &rec[3] && f.tail == &rec[4]);
        for (i = 0; i < 3; i++) { assert(rec[i].st == NVMTL_UP_BUSY); assert(rec[i].linked == 0); }

        /* un take limpia el identificador del registro 1: queda huérfano */
        assert(nvmtl_up_claim(&f, &rec[1]) == NVMTL_UP_CLAIM_LEFT);
        assert(rec[1].orphan == 1);
        assert(rec[0].orphan == 0 && rec[2].orphan == 0);

        assert(nvmtl_up_release_done(&rec[0]) == 0);
        assert(rec[0].st == NVMTL_UP_RELEASED && rec[0].body == 0);
        assert(nvmtl_up_release_done(&rec[1]) == 1);
        assert(rec[1].st == NVMTL_UP_BUSY && rec[1].body == 0);
        assert(nvmtl_up_release_done(&rec[2]) == 0);
        assert(rec[2].st == NVMTL_UP_RELEASED && rec[2].body == 0);

        /* release_done se llama fuera de la lista: no la toca */
        assert(f.n == 2 && f.head == &rec[3] && f.tail == &rec[4]);

        /* claim sobre un RELEASED: FREE, sin orphan, y su liberación devuelve 0 */
        nvmtl_up_rec_init(&r, NVMTL_UP_TEST_BODY(7));
        nvmtl_up_fifo_push(&f, &r);
        nvmtl_up_fifo_push(&f, &r);           /* un registro entra a lo sumo una vez */
        assert(f.n == 3 && f.head == &rec[3] && f.tail == &r);
        assert(nvmtl_up_claim(&f, &r) == NVMTL_UP_CLAIM_FINISH);
        assert(r.linked == 0 && f.n == 2);
        r.st = NVMTL_UP_RELEASED;
        assert(nvmtl_up_claim(&f, &r) == NVMTL_UP_CLAIM_FREE);
        assert(r.orphan == 0);
        assert(nvmtl_up_release_done(&r) == 0);
        assert(r.st == NVMTL_UP_RELEASED && r.body == 0);
    }

    /* ---------- 6. un registro perdido se queda LIVE y se libera como cualquier otro ---------- */
    {
        nvmtl_up_fifo g = { 0 };
        nvmtl_up_rec d[3];
        for (i = 0; i < 3; i++) nvmtl_up_rec_init(&d[i], NVMTL_UP_TEST_BODY(5 + i));
        for (i = 0; i < 3; i++) nvmtl_up_fifo_push(&g, &d[i]);

        polls = 0;
        k = nvmtl_up_sweep_collect(&g, NVMTL_UP_SWEEP_MAX, nvmtl_up_test_probe_drop, &polls, out);
        assert(polls == 3);                   /* perdido + 2 que corrieron */
        assert(k == 2);                       /* el perdido no cuenta contra max */
        assert(out[0] == &d[1] && out[1] == &d[2]);
        assert(g.n == 0 && g.head == 0 && g.tail == 0);
        assert(d[0].st == NVMTL_UP_LIVE && d[0].linked == 0);

        assert(nvmtl_up_release_done(&d[0]) == 0);
        assert(d[0].st == NVMTL_UP_RELEASED && d[0].body == 0);
        assert(nvmtl_up_release_done(out[0]) == 0 && out[0]->st == NVMTL_UP_RELEASED);
        assert(nvmtl_up_release_done(out[1]) == 0 && out[1]->st == NVMTL_UP_RELEASED);
    }

    /* ---------- 7. límite: max acota cuántos se reclaman en un barrido ---------- */
    {
        nvmtl_up_fifo h = { 0 };
        nvmtl_up_rec m[3];
        for (i = 0; i < 3; i++) nvmtl_up_rec_init(&m[i], NVMTL_UP_TEST_BODY(i));
        for (i = 0; i < 3; i++) nvmtl_up_fifo_push(&h, &m[i]);

        polls = 0;
        k = nvmtl_up_sweep_collect(&h, 2u, nvmtl_up_test_probe_run, &polls, out);
        assert(k == 2 && polls == 2);         /* se para en cuanto k == max */
        assert(h.n == 1 && h.head == &m[2] && h.tail == &m[2]);
        assert(m[2].st == NVMTL_UP_LIVE && m[2].linked == 1);

        assert(nvmtl_up_release_done(out[0]) == 0);
        assert(nvmtl_up_release_done(out[1]) == 0);
        assert(out[0]->st == NVMTL_UP_RELEASED && out[1]->st == NVMTL_UP_RELEASED);
        assert(out[0]->body == 0 && out[1]->body == 0);

        /* max = 0 no sondea nada */
        polls = 0;
        k = nvmtl_up_sweep_collect(&h, 0u, nvmtl_up_test_probe_run, &polls, out);
        assert(k == 0 && polls == 0 && h.n == 1);

        /* el siguiente barrido (otro upload) atrasa el resto */
        polls = 0;
        k = nvmtl_up_sweep_collect(&h, 2u, nvmtl_up_test_probe_run, &polls, out);
        assert(k == 1 && polls == 1 && h.n == 0);
        assert(nvmtl_up_release_done(out[0]) == 0);
        assert(out[0]->st == NVMTL_UP_RELEASED);
    }

    /* ---------- 8. límite: los sondeos acotan a 2 * max aunque no se libere nada ---------- */
    {
        nvmtl_up_fifo p = { 0 };
        nvmtl_up_rec a[5];
        for (i = 0; i < 5; i++) nvmtl_up_rec_init(&a[i], NVMTL_UP_TEST_BODY(i));
        for (i = 0; i < 5; i++) nvmtl_up_fifo_push(&p, &a[i]);

        polls = 0;
        k = nvmtl_up_sweep_collect(&p, 2u, nvmtl_up_test_probe_all_drop, &polls, out);
        assert(polls == 4);                   /* 2 * max sondeos y nada más */
        assert(k == 0);
        assert(p.n == 1 && p.head == &a[4] && p.tail == &a[4]);
        for (i = 0; i < 4; i++) assert(a[i].st == NVMTL_UP_LIVE && a[i].linked == 0);
        assert(a[4].st == NVMTL_UP_LIVE && a[4].linked == 1);

        /* los cuatro perdidos siguen LIVE y cada liberación devuelve 0 */
        for (i = 0; i < 4; i++) {
            assert(nvmtl_up_release_done(&a[i]) == 0);
            assert(a[i].st == NVMTL_UP_RELEASED && a[i].body == 0);
        }
    }

    return 0;
}
