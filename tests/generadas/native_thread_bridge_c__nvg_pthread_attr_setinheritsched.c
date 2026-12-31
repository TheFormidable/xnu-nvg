// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_pthread_attr_setinheritsched (native/thread_bridge.c), escrita por Qwen4 */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/thread_bridge.c"

/* Test for nvg_pthread_attr_setinheritsched() from native/thread_bridge.c.
 * Compiled right after #include "native/thread_bridge.c".
 *
 * Contract, derived by hand from the source:
 *   p == NULL                      -> 22  (EINVAL)
 *   a[0] != ATTR_MAGIC             -> 22  (EINVAL)   [get_attr]
 *   a[2] > 1                       -> 22  (EINVAL)   [get_attr]
 *   a[4..6] != 0                   -> 95  (ENOTSUP)  [get_attr]
 *   inherit == 0 || inherit == 1   ->  0
 *   any other inherit              -> 22  (EINVAL)
 * The 56-byte attribute is never written by this setter (success or failure),
 * the stack word a[1] is only read, never validated, and errno is untouched.
 *
 * IMPORTANT (this is what broke the previous revision): the bridge compares
 * the RAW integers 0 and 1.  It never consults PTHREAD_INHERIT_SCHED /
 * PTHREAD_EXPLICIT_SCHED, and those macros are not guaranteed to hold 0/1 on
 * every host (that assumption made the PTHREAD_EXPLICIT_SCHED case fail).
 * So the accepted values are exercised as literals, hand-computed. */
#include <assert.h>
#include <errno.h>
#include <limits.h>
#include <stdint.h>
#include <string.h>

/* word i (0..6) of the opaque 56-byte attribute = 7 x uint64_t */
static uint64_t attr_word(const void *p, unsigned i)
{
    uint64_t v;
    memcpy(&v, (const unsigned char *)p + (size_t)i * 8u, sizeof v);
    return v;
}

static void attr_set_word(void *p, unsigned i, uint64_t v)
{
    memcpy((unsigned char *)p + (size_t)i * 8u, &v, sizeof v);
}

/* freshly initialised attribute: magic + 8 MiB stack + all-zero tail */
static void attr_is_default(const void *p)
{
    assert(attr_word(p, 0) == UINT64_C(0x4e56474154545231)); /* ATTR_MAGIC */
    assert(attr_word(p, 1) == 8u * 1024u * 1024u);           /* 8388608    */
    assert(attr_word(p, 2) == 0u);
    assert(attr_word(p, 3) == 0u);
    assert(attr_word(p, 4) == 0u);
    assert(attr_word(p, 5) == 0u);
    assert(attr_word(p, 6) == 0u);
}

int main(void)
{
    unsigned char attr[ATTR_BYTES];                 /* 56 bytes */
    static _Alignas(4096) unsigned char caller_stack[65536];
    /* every one of these must be rejected with 22: only 0 and 1 are legal */
    const int bad[] = { -2147483647 - 1, /* INT_MIN */
                        -2, -1, 2, 3, 7, 100, 65536, 2147483647 /* INT_MAX */ };
    const size_t nbad = sizeof bad / sizeof bad[0];
    unsigned i;

    /* ---- 1. NULL attribute pointer: 22 regardless of the value ---- */
    assert(nvg_pthread_attr_setinheritsched(NULL, 0) == 22);
    assert(nvg_pthread_attr_setinheritsched(NULL, 1) == 22);
    assert(nvg_pthread_attr_setinheritsched(NULL, -1) == 22);
    assert(nvg_pthread_attr_setinheritsched(NULL, 2) == 22);

    /* ---- 2. never-initialised buffer (all zeros): bad magic -> 22 ---- */
    memset(attr, 0, sizeof attr);
    assert(nvg_pthread_attr_setinheritsched(attr, 0) == 22);
    assert(nvg_pthread_attr_setinheritsched(attr, 1) == 22);
    assert(attr_word(attr, 0) == 0u);        /* nothing written */
    assert(attr_word(attr, 1) == 0u);

    /* ---- 3. foreign magic (0xABABABABABABABAB) -> 22, buffer untouched ---- */
    memset(attr, 0xAB, sizeof attr);
    assert(nvg_pthread_attr_setinheritsched(attr, 1) == 22);
    for (i = 0; i < 7u; i++)
        assert(attr_word(attr, i) == UINT64_C(0xABABABABABABABAB));

    /* ---- 4. magic off by a single bit -> 22 ---- */
    assert(nvg_pthread_attr_init(attr) == 0);
    attr_set_word(attr, 0, UINT64_C(0x4e56474154545231) ^ UINT64_C(1));
    assert(nvg_pthread_attr_setinheritsched(attr, 0) == 22);
    assert(attr_word(attr, 0) == UINT64_C(0x4e56474154545230));
    assert(attr_word(attr, 1) == 8388608u);

    /* ---- 5. fresh attribute keeps its defaults ---- */
    assert(nvg_pthread_attr_init(attr) == 0);
    attr_is_default(attr);

    /* ---- 6. the two legal raw values: 0 (inherited) and 1 (explicit) ---- */
    assert(nvg_pthread_attr_setinheritsched(attr, 0) == 0);
    assert(nvg_pthread_attr_setinheritsched(attr, 1) == 0);
    assert(nvg_pthread_attr_setinheritsched(attr, 0) == 0);   /* idempotent */
    assert(nvg_pthread_attr_setinheritsched(attr, 1) == 0);
    attr_is_default(attr);            /* pure setter: no side effect at all */

    /* ---- 7. every other value: 22, attribute untouched ---- */
    for (i = 0; i < nbad; i++) {
        assert(nvg_pthread_attr_setinheritsched(attr, bad[i]) == 22);
        attr_is_default(attr);
    }

    /* ---- 8. errno is preserved on both paths (function never sets it) ---- */
    errno = EBUSY;                    /* 16 */
    assert(nvg_pthread_attr_setinheritsched(attr, 1) == 0);
    assert(errno == EBUSY);
    errno = EBUSY;
    assert(nvg_pthread_attr_setinheritsched(attr, 5) == 22);
    assert(errno == EBUSY);

    /* ---- 9. works after a non-default stack size and preserves it ---- */
    assert(nvg_pthread_attr_setstacksize(attr, 1024u * 1024u) == 0);
    assert(attr_word(attr, 1) == 1048576u);
    assert(nvg_pthread_attr_setinheritsched(attr, 1) == 0);
    assert(attr_word(attr, 0) == UINT64_C(0x4e56474154545231));
    assert(attr_word(attr, 1) == 1048576u);
    assert(nvg_pthread_attr_setinheritsched(attr, 0) == 0);
    assert(attr_word(attr, 1) == 1048576u);
    assert(nvg_pthread_attr_setstacksize(attr, 16384u) == 0);   /* minimum */
    assert(attr_word(attr, 1) == 16384u);
    assert(nvg_pthread_attr_setinheritsched(attr, 1) == 0);
    assert(attr_word(attr, 1) == 16384u);

    /* ---- 10. the size word is only read back, never validated ---- */
    attr_set_word(attr, 1, 0u);
    assert(nvg_pthread_attr_setinheritsched(attr, 0) == 0);
    assert(attr_word(attr, 1) == 0u);
    attr_set_word(attr, 1, UINT64_C(0xFFFFFFFFFFFFFFFF));
    assert(nvg_pthread_attr_setinheritsched(attr, 1) == 0);
    assert(attr_word(attr, 1) == UINT64_C(0xFFFFFFFFFFFFFFFF));
    attr_set_word(attr, 1, 8388608u);

    /* ---- 11. detach-state word a[2] must be 0 or 1 ---- */
    attr_set_word(attr, 2, 2u);
    assert(nvg_pthread_attr_setinheritsched(attr, 0) == 22);
    assert(attr_word(attr, 2) == 2u);        /* untouched */
    attr_set_word(attr, 2, 1u);
    assert(nvg_pthread_attr_setinheritsched(attr, 1) == 0);
    attr_set_word(attr, 2, 0u);
    assert(nvg_pthread_attr_setinheritsched(attr, 0) == 0);

    /* ---- 12. reserved words a[4..6] non-zero: 95, buffer untouched ---- */
    attr_set_word(attr, 4, 1u);
    assert(nvg_pthread_attr_setinheritsched(attr, 1) == 95);
    assert(attr_word(attr, 4) == 1u);
    attr_set_word(attr, 4, 0u);

    attr_set_word(attr, 5, UINT64_C(0x1234));
    assert(nvg_pthread_attr_setinheritsched(attr, 0) == 95);
    assert(attr_word(attr, 5) == UINT64_C(0x1234));
    attr_set_word(attr, 5, 0u);

    attr_set_word(attr, 6, UINT64_C(0x8000000000000001));
    assert(nvg_pthread_attr_setinheritsched(attr, 1) == 95);
    assert(attr_word(attr, 6) == UINT64_C(0x8000000000000001));
    attr_set_word(attr, 6, 0u);
    assert(nvg_pthread_attr_setinheritsched(attr, 1) == 0);    /* clean again */

    /* ---- 13. caller stack in a[3] is NOT a reserved field: still 0 ---- */
    attr_set_word(attr, 3, UINT64_C(0xDEADBEEF));
    assert(nvg_pthread_attr_setinheritsched(attr, 0) == 0);
    assert(attr_word(attr, 3) == UINT64_C(0xDEADBEEF));
    attr_set_word(attr, 3, 0u);

    /* ---- 14. real pthread_attr_setstack path (skipped if host refuses) ---- */
    if (nvg_pthread_attr_setstack(attr, caller_stack, sizeof caller_stack) == 0) {
        assert(attr_word(attr, 1) == 65536u);
        assert(attr_word(attr, 3) == (uint64_t)(uintptr_t)caller_stack);
        assert(nvg_pthread_attr_setinheritsched(attr, 1) == 0);
        assert(attr_word(attr, 0) == UINT64_C(0x4e56474154545231));
        assert(attr_word(attr, 1) == 65536u);
        assert(attr_word(attr, 3) == (uint64_t)(uintptr_t)caller_stack);
    }

    /* ---- 15. destroyed attribute: magic zeroed -> 22, nothing resurrected ---- */
    assert(nvg_pthread_attr_init(attr) == 0);
    assert(nvg_pthread_attr_destroy(attr) == 0);
    assert(attr_word(attr, 0) == 0u);
    assert(nvg_pthread_attr_setinheritsched(attr, 0) == 22);
    assert(nvg_pthread_attr_setinheritsched(attr, 1) == 22);
    assert(attr_word(attr, 0) == 0u);

    /* ---- 16. an independent attribute is unaffected ---- */
    {
        unsigned char other[ATTR_BYTES];
        assert(nvg_pthread_attr_init(other) == 0);
        assert(nvg_pthread_attr_setinheritsched(other, 1) == 0);
        assert(nvg_pthread_attr_setinheritsched(attr, 0) == 22);   /* attr dead */
        assert(nvg_pthread_attr_setinheritsched(other, 0) == 0);
        assert(nvg_pthread_attr_setinheritsched(other, 2) == 22);
        assert(nvg_pthread_attr_destroy(other) == 0);
    }

    return 0;
}
