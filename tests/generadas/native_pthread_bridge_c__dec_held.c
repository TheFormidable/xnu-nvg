// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de dec_held (native/pthread_bridge.c), escrita por Qwen4 */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/pthread_bridge.c"

/* Prueba de dec_held(): decremento atómico con saturación en 0.
 * Se compila justo después del #include de native/pthread_bridge.c. */
#include <assert.h>
#include <limits.h>
#include <pthread.h>
#include <stdio.h>

static void st(unsigned *v, unsigned x){ __atomic_store_n(v, x, __ATOMIC_RELEASE); }
static unsigned rd(const unsigned *v){ return __atomic_load_n(v, __ATOMIC_ACQUIRE); }

struct job { unsigned *v; unsigned n; int dec; };

static void *worker(void *arg){
    struct job *j = (struct job *)arg;
    for (unsigned i = 0; i < j->n; i++){
        if (j->dec) dec_held(j->v);   /* resta si c != 0 */
        else        inc(j->v);        /* suma siempre   */
    }
    return NULL;
}

#define MAXT 8
static void run(int nthreads, unsigned each, int dec, unsigned *v){
    pthread_t t[MAXT];
    struct job j[MAXT];
    assert(nthreads > 0 && nthreads <= MAXT);
    for (int i = 0; i < nthreads; i++){
        j[i].v = v; j[i].n = each; j[i].dec = dec;
        assert(pthread_create(&t[i], NULL, worker, &j[i]) == 0);
    }
    for (int i = 0; i < nthreads; i++) assert(pthread_join(t[i], NULL) == 0);
}

int main(void){
    unsigned v;

    /* ---------- casos normales ---------- */
    st(&v, 5u);  dec_held(&v);            assert(rd(&v) == 4u);
    st(&v, 2u);  dec_held(&v);            assert(rd(&v) == 1u);
    st(&v, 1u);  dec_held(&v);            assert(rd(&v) == 0u);
    st(&v, 10u);
    for (int i = 0; i < 4; i++) dec_held(&v);   /* 10 - 4 = 6 */
    assert(rd(&v) == 6u);

    /* ---------- límite inferior: satura en 0, nunca envuelve ---------- */
    st(&v, 0u);  dec_held(&v);            assert(rd(&v) == 0u);
    st(&v, 0u);  dec_held(&v); dec_held(&v); dec_held(&v);
    assert(rd(&v) == 0u);
    st(&v, 1u);  dec_held(&v);            assert(rd(&v) == 0u);
    dec_held(&v); dec_held(&v);           assert(rd(&v) == 0u);   /* no pasa a UINT_MAX */

    /* ---------- límites superiores / sin desbordes ---------- */
    st(&v, UINT_MAX);      dec_held(&v);  assert(rd(&v) == UINT_MAX - 1u);
    st(&v, 0x80000000u);   dec_held(&v);  assert(rd(&v) == 0x7FFFFFFFu);
    st(&v, UINT_MAX);
    for (int i = 0; i < 1000; i++) dec_held(&v);   /* 4294967295 - 1000 */
    assert(rd(&v) == UINT_MAX - 1000u);

    /* ---------- sobre el campo held real de un nodo de la tabla ---------- */
    struct node *n0 = NODE(&kmutex, 0);
    n0->refs = 7u; n0->held = 3u;
    dec_held(&n0->held); dec_held(&n0->held);
    assert(n0->held == 1u);
    assert(n0->refs == 7u);                 /* no toca campos vecinos */
    dec_held(&n0->held);                    assert(n0->held == 0u);
    dec_held(&n0->held);                    assert(n0->held == 0u);
    n0->refs = 0u; n0->held = 0u;

    /* ---------- concurrencia: 4 x 250 = 1000 exactos ---------- */
    st(&v, 1000u);
    run(4, 250, 1, &v);
    assert(rd(&v) == 0u);

    /* ---------- concurrencia: más decrementos que valor -> se queda en 0 ---------- */
    st(&v, 100u);
    run(8, 20, 1, &v);                      /* 8*20 = 160 > 100 */
    assert(rd(&v) == 0u);

    /* ---------- concurrencia desde 0: nunca envuelve ---------- */
    st(&v, 0u);
    run(8, 500, 1, &v);
    assert(rd(&v) == 0u);

    /* ---------- concurrencia: 2 hilos con 1 unidad, solo uno la quita ---------- */
    st(&v, 1u);
    run(2, 1, 1, &v);
    assert(rd(&v) == 0u);

    /* ---------- inc/dec_held entrelazados: balance exacto ---------- */
    st(&v, 0u);
    run(4, 250, 0, &v);                     /* 4*250 = 1000 sumas */
    assert(rd(&v) == 1000u);
    run(4, 250, 1, &v);                     /* 4*250 = 1000 restas */
    assert(rd(&v) == 0u);

    /* ---------- barrido largo secuencial ---------- */
    st(&v, 65536u);
    for (unsigned i = 0; i < 65536u; i++) dec_held(&v);
    assert(rd(&v) == 0u);
    dec_held(&v);
    assert(rd(&v) == 0u);

    printf("dec_held: ok\n");
    return 0;
}
