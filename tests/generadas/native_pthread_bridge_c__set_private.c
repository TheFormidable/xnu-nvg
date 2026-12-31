// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de set_private (native/pthread_bridge.c), escrita por Qwen4 */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/pthread_bridge.c"

/* Test for the static helper set_private(const void *p, int max, int value)
 * compiled right after #include "native/pthread_bridge.c".
 *
 * Contract being checked:
 *   k = attr_get(p)            (NULL -> -1, otherwise the raw int32 word)
 *   if (k < 0 || k > max || value < 0 || value > 1) -> 22 (EINVAL)
 *   else if (value == 1)                            -> 95 (ENOTSUP)
 *   else                                             ->  0
 * The buffer is never written by set_private.
 */
#include <assert.h>
#include <limits.h>
#include <stdint.h>
#include <string.h>

/* raw 32-bit attribute word, stored exactly like attr_put()/attr_get() do */
static void put_attr(void *p, int32_t v){ memcpy(p, &v, 4); }
static int32_t get_attr(const void *p){ int32_t v; memcpy(&v, p, 4); return v; }

int main(void){
    int32_t a;

    /* ---------- accepted: value == 0 and 0 <= k <= max ---------- */
    put_attr(&a, 0); assert(set_private(&a, 2, 0) == 0);      /* k=0, max=2 */
    assert(get_attr(&a) == 0);                                /* untouched */
    put_attr(&a, 1); assert(set_private(&a, 2, 0) == 0);      /* k=1, max=2 */
    put_attr(&a, 2); assert(set_private(&a, 2, 0) == 0);      /* k == max   */
    put_attr(&a, 0); assert(set_private(&a, 0, 0) == 0);      /* max == 0   */
    put_attr(&a, 2); assert(set_private(&a, INT_MAX, 0) == 0);/* huge max   */

    /* ---------- value == 1 is refused with ENOTSUP (95) ---------- */
    put_attr(&a, 0); assert(set_private(&a, 2, 1) == 95);
    put_attr(&a, 1); assert(set_private(&a, 2, 1) == 95);
    put_attr(&a, 2); assert(set_private(&a, 2, 1) == 95);
    put_attr(&a, 0); assert(set_private(&a, 0, 1) == 95);
    assert(get_attr(&a) == 0);                                /* untouched */

    /* ---------- value outside {0,1} -> EINVAL (22) ---------- */
    put_attr(&a, 0);
    assert(set_private(&a, 2, -1) == 22);
    assert(set_private(&a, 2,  2) == 22);
    assert(set_private(&a, 2, INT_MIN) == 22);
    assert(set_private(&a, 2, INT_MAX) == 22);
    assert(get_attr(&a) == 0);

    /* ---------- NULL pointer: attr_get() yields -1 -> 22 ---------- */
    assert(set_private(NULL, 2, 0) == 22);
    assert(set_private(NULL, 2, 1) == 22);
    assert(set_private(NULL, 0, 0) == 22);

    /* ---------- negative kind -> 22 ---------- */
    put_attr(&a, -1); assert(set_private(&a, 2, 0) == 22);
    put_attr(&a, -2); assert(set_private(&a, 2, 0) == 22);
    put_attr(&a, INT32_MIN); assert(set_private(&a, 2, 0) == 22);
    put_attr(&a, -1); assert(set_private(&a, 2, 1) == 22);    /* bad kind wins */

    /* ---------- kind > max -> 22 ---------- */
    put_attr(&a, 3); assert(set_private(&a, 2, 0) == 22);     /* 3 > 2 */
    put_attr(&a, 2); assert(set_private(&a, 1, 0) == 22);     /* 2 > 1 */
    put_attr(&a, 1); assert(set_private(&a, 0, 0) == 22);     /* 1 > 0 */
    put_attr(&a, INT32_MAX); assert(set_private(&a, 2, 0) == 22);
    put_attr(&a, 0); assert(set_private(&a, -1, 0) == 22);    /* 0 > -1 */
    put_attr(&a, 0); assert(set_private(&a, INT_MIN, 0) == 22);

    /* ---------- both arguments bad -> still 22 ---------- */
    put_attr(&a, 7);  assert(set_private(&a, 2, 5) == 22);
    put_attr(&a, -3); assert(set_private(&a, 2, -7) == 22);

    /* ---------- pure and deterministic ---------- */
    put_attr(&a, 2);
    assert(set_private(&a, 2, 1) == 95);
    assert(set_private(&a, 2, 1) == 95);
    assert(set_private(&a, 2, 0) == 0);
    assert(get_attr(&a) == 2);                                /* never written */

    /* ---------- against a real attribute object ---------- */
    {
        int32_t m;
        assert(nvg_pthread_mutexattr_init(&m) == 0);          /* kind 0 */
        assert(set_private(&m, 2, 0) == 0);
        assert(set_private(&m, 2, 1) == 95);
        assert(nvg_pthread_mutexattr_settype(&m, 2) == 0);    /* kind 2 */
        assert(set_private(&m, 2, 0) == 0);
        assert(set_private(&m, 1, 0) == 22);                  /* 2 > max 1 */
        assert(nvg_pthread_mutexattr_destroy(&m) == 0);       /* kind -1 */
        assert(set_private(&m, 2, 0) == 22);                  /* k < 0 */
    }

    return 0;
}
