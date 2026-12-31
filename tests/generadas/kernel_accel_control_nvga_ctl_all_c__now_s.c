// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de now_s (kernel/accel/control/nvga_ctl_all.c), escrita por Qwen4 */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/accel/control/nvga_ctl_all.c"

/* Prueba de now_s(): el reloj monótono del driver, en segundos con fracción de nanosegundo.
 * Se compila justo después del #include de kernel/accel/control/nvga_ctl_all.c. */
#include <assert.h>
#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <time.h>
#include <unistd.h>

/* duerme `ms` milisegundos; nanosleep nunca duerme menos de lo pedido (sólo puede dormir más) */
static void nap_ms(long ms)
{
    struct timespec rq = { ms / 1000, (ms % 1000) * 1000000L };
    struct timespec rm;
    while (nanosleep(&rq, &rm) == -1 && errno == EINTR)
        rq = rm;
}

/* la misma lectura, sacada directamente de clock_gettime, para contrastar la fórmula */
static double ref_now_s(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double) t.tv_sec + (double) t.tv_nsec / 1e9;
}

int main(void)
{
    /* ---- caso normal: un número finito de segundos, no negativo ---- */
    double a = now_s();
    assert(isfinite(a));
    assert(a >= 0.0);

    /* ---- la fórmula: tv_sec + tv_nsec/1e9, con la fracción conservada ---- */
    struct timespec t;
    assert(clock_gettime(CLOCK_MONOTONIC, &t) == 0);
    double v = now_s();                       /* leída después de t: v >= expect */
    double expect = (double) t.tv_sec + (double) t.tv_nsec / 1e9;
    assert(v >= expect);
    assert(v - expect < 1e-3);                /* las dos llamadas tardan mucho menos de 1 ms */

    /* ---- contraste con una lectura de referencia tomada entre dos now_s() ---- */
    double t0 = now_s();
    double r0 = ref_now_s();
    double r1 = ref_now_s();
    double t1 = now_s();
    assert(r0 >= t0);                         /* r0 se lee después de t0 */
    assert(r1 <= t1);                         /* r1 se lee antes de t1 */
    assert(r1 >= r0);                         /* el reloj no retrocede */
    assert(r1 - r0 < 1e-3);                   /* dos llamadas seguidas: menos de 1 ms */
    assert(t1 - t0 < 1e-3);

    /* ---- límite inferior: dos llamadas seguidas apenas se separan ---- */
    double p0 = now_s();
    double p1 = now_s();
    assert(p1 >= p0);
    assert(p1 - p0 < 1e-3);

    /* ---- caso normal con hueco conocido: 100 ms dormidos ---- */
    double s0 = now_s();
    nap_ms(100);
    double s1 = now_s();
    double d = s1 - s0;
    assert(d >= 0.1);                         /* 100 ms = 0.1 s como mínimo */
    assert(d < 1.0);                          /* ni un segundo: la fracción no se trunca a entero */

    /* ---- hueco mayor: 250 ms dormidos ---- */
    double g0 = now_s();
    nap_ms(250);
    double g1 = now_s();
    assert(g1 - g0 >= 0.25);                  /* 250 ms = 0.25 s como mínimo */
    assert(g1 - g0 < 5.0);                    /* y sin desbordes ni saltos absurdos */
    assert(g0 >= s1);                         /* sigue el mismo reloj que antes */

    /* ---- la suma de los delta parciales reconstruye el total: 3 x 30 ms = 90 ms ---- */
    double acc = 0.0;
    double prev = now_s();
    for (int i = 0; i < 3; i++) {
        nap_ms(30);
        double cur = now_s();
        assert(cur >= prev);                  /* cada delta es no negativo */
        acc += cur - prev;
        prev = cur;
    }
    assert(acc >= 0.09);                      /* 90 ms como mínimo */
    assert(acc < 1.0);                        /* y muy por debajo de un segundo */

    /* ---- monotonía estricta en una ráfaga larga: nunca retrocede, siempre finita ---- */
    double last = now_s();
    for (int i = 0; i < 100000; i++) {
        double x = now_s();
        assert(isfinite(x));
        assert(x >= last);
        last = x;
    }
    assert(last >= a);                        /* el último valor no puede ser menor que el primero */

    /* ---- sin deriva tras una espera larga: la lectura sigue siendo coherente ---- */
    nap_ms(50);
    double after = now_s();
    double ref = ref_now_s();
    assert(after <= ref);                     /* after se lee antes de ref */
    assert(ref - after < 1e-3);
    assert(isfinite(after));

    printf("ok: now_s\n");
    return 0;
}
