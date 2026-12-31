// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_lock_wait_now (native/lock_wait.h), escrita por Qwen4 */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/lock_wait.h"

/* ---------------------------------------------------------------------------
 * Test de nvg_lock_wait_now()  (native/lock_wait.h)
 * Se compila JUSTO DESPUES de  #include "native/lock_wait.h"
 * Solo se usan queacias estandar del sistema; la funcion NO se copia aqui.
 * ------------------------------------------------------------------------ */
#include <assert.h>
#include <errno.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <time.h>

#define NS_S  1000000000u                 /* 1 s   = 1 000 000 000 ns        */
#define NS_MS 1000000u                    /* 1 ms  =     1 000 000 ns        */
/* Limite sin desbordamiento:
 *   2^64 = 18 446 744 073 709 551 616
 *   18 446 744 072 * 1e9 + 999 999 999 = 18 446 744 072 999 999 999 < 2^64
 * => con tv_sec <= 18 446 744 072 (~584 anios de uptime) el producto cabe. */
#define SEC_NO_OVERFLOW 18446744072ULL

/* Valor de referencia calculado a mano: tv_sec * 1e9 + tv_nsec */
static uint64_t ref_mono_ns(void)
{
    struct timespec t;
    int rc = clock_gettime(CLOCK_MONOTONIC, &t);
    assert(rc == 0 && "CLOCK_MONOTONIC debe existir en el host");
    assert(t.tv_sec >= 0);
    assert(t.tv_nsec >= 0 && t.tv_nsec < 1000000000);
    return (uint64_t)t.tv_sec * 1000000000u + (uint64_t)t.tv_nsec;
}

/* nanosleep puede ser interrumpido por senal: se reintenta con el remanente */
static void nap_ns(uint64_t ns)
{
    struct timespec req, rem;
    req.tv_sec  = (time_t)(ns / 1000000000u);
    req.tv_nsec = (long)(ns % 1000000000u);
    while (req.tv_sec != 0 || req.tv_nsec != 0) {
        int rc = nanosleep(&req, &rem);
        if (rc == 0) return;
        assert(errno == EINTR);
        req = rem;
    }
}

#define NTH 4
struct th { uint64_t t0, t1; };
static struct th th[NTH];

static void *worker(void *arg)
{
    struct th *w = (struct th *)arg;
    w->t0 = nvg_lock_wait_now();
    nap_ns(NS_MS);                       /* 1 ms */
    w->t1 = nvg_lock_wait_now();
    return NULL;
}

int main(void)
{
    /* --- 1. Caso normal: valor == tv_sec*1e9 + tv_nsec de CLOCK_MONOTONIC --- */
    struct timespec t;
    assert(clock_gettime(CLOCK_MONOTONIC, &t) == 0);
    uint64_t lo = ref_mono_ns();
    uint64_t v  = nvg_lock_wait_now();
    uint64_t hi = ref_mono_ns();

    assert(v >= lo && v <= hi);                    /* encajado entre 2 refs   */
    assert(v > 0);                                 /* reloj arranca en el boot*/
    assert(v != UINT64_MAX);
    assert(v < SEC_NO_OVERFLOW * 1000000000ULL);   /* sin desbordar           */

    uint64_t sec = v / NS_S, nsec = v % NS_S;
    assert(nsec < NS_S);                           /* 0 .. 999 999 999        */
    assert(sec == (uint64_t)t.tv_sec || sec == (uint64_t)t.tv_sec + 1);
    if (sec == (uint64_t)t.tv_sec)
        assert(nsec >= (uint64_t)t.tv_nsec);       /* v se leyó despues de t  */

    /* --- 2. Monotonia: nunca decrece, ni en un bucle largo ---------------- */
    uint64_t first = v, prev = v;
    for (int i = 0; i < 100000; i++) {
        uint64_t cur = nvg_lock_wait_now();
        assert(cur >= prev);
        prev = cur;
    }
    assert(prev >= first);
    assert(prev - first < 100ULL * 1000 * NS_MS);  /* < 100 s: cota generosa  */

    /* --- 3. Es MONOTONIC, no la hora de pared ----------------------------- */
    struct timespec rt;
    assert(clock_gettime(CLOCK_REALTIME, &rt) == 0);
    uint64_t rt_ns = (uint64_t)rt.tv_sec * 1000000000u + (uint64_t)rt.tv_nsec;
    uint64_t mt_ns = ref_mono_ns();
    if (rt_ns > mt_ns + NS_S) {                    /* uptime > 1 s            */
        uint64_t now = nvg_lock_wait_now();
        assert(now <= mt_ns);
        assert(rt_ns - now > NS_S);                /* >= 1 s de la hora de pared */
    }

    /* --- 4. Limite temporal: mide esperas reales (2 ms = 2 000 000 ns) ---- */
    uint64_t a0 = nvg_lock_wait_now();
    struct timespec r0;
    assert(clock_gettime(CLOCK_MONOTONIC, &r0) == 0);
    nap_ns(2 * NS_MS);
    struct timespec r1;
    assert(clock_gettime(CLOCK_MONOTONIC, &r1) == 0);
    uint64_t a1 = nvg_lock_wait_now();

    uint64_t d_fn  = a1 - a0;                      /* lo que reporta la funcion */
    uint64_t d_ref = ((uint64_t)r1.tv_sec * 1000000000u + (uint64_t)r1.tv_nsec)
                   - ((uint64_t)r0.tv_sec * 1000000000u + (uint64_t)r0.tv_nsec);
    assert(d_fn  >= 2 * NS_MS);                    /* nanosleep >= 2 ms       */
    assert(d_ref >= 2 * NS_MS);
    assert(d_fn + 10 * NS_MS >= d_ref);            /* ambas ventanas coinciden */
    assert(d_ref + 10 * NS_MS >= d_fn);
    assert(d_fn < 60ULL * 1000 * NS_MS);           /* < 60 s: cota generosa   */

    /* --- 5. Uso real: campo 'since' de struct nvg_lock_wait (3 ms) -------- */
    struct nvg_lock_wait w = { .name = "test_lock", .holder = "nvg_test_fn" };
    uint64_t since = nvg_lock_wait_now();
    w.since = since;
    nap_ns(3 * NS_MS);
    uint64_t waited = nvg_lock_wait_now() - w.since;   /* sin underflow       */
    assert(waited >= 3 * NS_MS);                      /* 3 ms = 3 000 000 ns */
    atomic_fetch_add(&w.waits, 1);
    atomic_fetch_add(&w.total_ns, waited);
    if (waited > atomic_load(&w.max_ns)) atomic_store(&w.max_ns, waited);
    assert(atomic_load(&w.waits)    == 1);
    assert(atomic_load(&w.total_ns) == waited);
    assert(atomic_load(&w.max_ns)   == waited);

    /* --- 6. Concurrencia: 4 hilos leen el mismo reloj monotono ------------ */
    uint64_t glo = ref_mono_ns();
    pthread_t id[NTH];
    for (int i = 0; i < NTH; i++) assert(pthread_create(&id[i], NULL, worker, &th[i]) == 0);
    for (int i = 0; i < NTH; i++) assert(pthread_join(id[i], NULL) == 0);
    uint64_t ghi = ref_mono_ns();

    for (int i = 0; i < NTH; i++) {
        assert(th[i].t0 >= glo && th[i].t0 <= ghi);
        assert(th[i].t1 >= th[i].t0 && th[i].t1 <= ghi);
        assert(th[i].t1 - th[i].t0 >= NS_MS);       /* durmieron 1 ms         */
    }

    /* --- 7. Coste: 10 000 lecturas << 1 s (es un trylock barato) ---------- */
    uint64_t c0 = nvg_lock_wait_now();
    for (int i = 0; i < 10000; i++) (void)nvg_lock_wait_now();
    uint64_t c1 = nvg_lock_wait_now();
    assert(c1 >= c0);
    assert(c1 - c0 < NS_S);                         /* < 1 000 000 000 ns    */

    printf("nvg_lock_wait_now: OK (valor ~%llu s, 100k lecturas monotonicas)\n",
           (unsigned long long)(prev / NS_S));
    return 0;
}
