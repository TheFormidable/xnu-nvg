// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_pthread_attr_setschedparam (native/thread_bridge.c), escrita por Qwen4 */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/thread_bridge.c"

/* Test for nvg_pthread_attr_setschedparam (native/thread_bridge.c).
 * Compiled right after #include "thread_bridge.c" -> no prototypes/types copied. */
#include <assert.h>
#include <limits.h>
#include <stdint.h>
#include <string.h>

/* word i of the 56-byte opaque attr blob (7 x uint64) */
static uint64_t rd(const void *p,unsigned i){uint64_t v;memcpy(&v,(const unsigned char*)p+i*8,8);return v;}
static void wr(void *p,unsigned i,uint64_t v){memcpy((unsigned char*)p+i*8,&v,8);}
static int blob_eq(const void *a,const void *b){return memcmp(a,b,ATTR_BYTES)==0;}

int main(void){
    unsigned char p[ATTR_BYTES];
    unsigned char ref[ATTR_BYTES];
    int z=0, one=1, neg=-1, big=INT_MAX, small=INT_MIN, big2=2;

    /* ---- 1. normal path: freshly initialised attr, priority 0 accepted ---- */
    assert(nvg_pthread_attr_init(p)==0);
    assert(rd(p,0)==ATTR_MAGIC);                 /* 0x4e56474154545231 */
    assert(rd(p,1)==8388608u);                   /* DEFAULT_STACK = 8*1024*1024 */
    assert(rd(p,2)==0 && rd(p,3)==0);
    memcpy(ref,p,ATTR_BYTES);
    assert(nvg_pthread_attr_setschedparam(p,&z)==0);
    /* pure validator: blob must be untouched (magic, stack size, flags) */
    assert(blob_eq(p,ref));
    assert(rd(p,1)==8388608u);

    /* ---- 2. any non-zero priority is rejected with EINVAL (22) ---- */
    assert(nvg_pthread_attr_setschedparam(p,&one)==22);
    assert(nvg_pthread_attr_setschedparam(p,&big2)==22);
    assert(nvg_pthread_attr_setschedparam(p,&neg)==22);
    assert(nvg_pthread_attr_setschedparam(p,&big)==22);
    assert(nvg_pthread_attr_setschedparam(p,&small)==22);
    /* rejection must not corrupt the attr: still usable */
    assert(blob_eq(p,ref));
    assert(nvg_pthread_attr_setschedparam(p,&z)==0);

    /* ---- 3. NULL arguments -> EINVAL (22) ---- */
    assert(nvg_pthread_attr_setschedparam(NULL,&z)==22);
    assert(nvg_pthread_attr_setschedparam(p,NULL)==22);
    assert(nvg_pthread_attr_setschedparam(NULL,NULL)==22);

    /* ---- 4. bad magic -> EINVAL (22) ---- */
    memcpy(ref,p,ATTR_BYTES);
    wr(p,0,0u);                                  /* magic cleared */
    assert(nvg_pthread_attr_setschedparam(p,&z)==22);
    wr(p,0,ATTR_MAGIC-1u);                       /* off-by-one magic */
    assert(nvg_pthread_attr_setschedparam(p,&z)==22);
    wr(p,0,ATTR_MAGIC);                          /* restore */

    /* ---- 5. a[2] > 1 (bad detachstate) -> EINVAL (22) ---- */
    wr(p,2,2u);
    assert(nvg_pthread_attr_setschedparam(p,&z)==22);
    wr(p,2,1u);                                  /* 1 is legal */
    assert(nvg_pthread_attr_setschedparam(p,&z)==0);
    wr(p,2,0u);

    /* ---- 6. reserved words a[4..6] non-zero -> ENOTSUP (95) ---- */
    wr(p,4,1u);
    assert(nvg_pthread_attr_setschedparam(p,&z)==95);
    wr(p,4,0u); wr(p,5,1u);
    assert(nvg_pthread_attr_setschedparam(p,&z)==95);
    wr(p,5,0u); wr(p,6,UINT64_C(0x8000000000000000));
    assert(nvg_pthread_attr_setschedparam(p,&z)==95);
    wr(p,6,0u);
    /* back to a clean blob */
    assert(nvg_pthread_attr_setschedparam(p,&z)==0);

    /* ---- 7. check order: magic/a[2] (22) wins over reserved words (95) ---- */
    wr(p,2,2u); wr(p,4,1u);
    assert(nvg_pthread_attr_setschedparam(p,&z)==22);
    wr(p,2,0u); wr(p,4,0u);
    /* but a[2]==1 with a reserved word set still reports 95 */
    wr(p,2,1u); wr(p,6,7u);
    assert(nvg_pthread_attr_setschedparam(p,&z)==95);
    wr(p,2,0u); wr(p,6,0u);

    /* ---- 8. a[3] (caller stack) is deliberately ignored, not "reserved" ---- */
    wr(p,3,UINT64_C(0x1234));
    assert(nvg_pthread_attr_setschedparam(p,&z)==0);
    assert(nvg_pthread_attr_setschedparam(p,&one)==22);
    wr(p,3,0u);

    /* ---- 9. compatible with the other setters ---- */
    assert(nvg_pthread_attr_init(p)==0);
    assert(nvg_pthread_attr_setstacksize(p,1048576u)==0);
    assert(rd(p,1)==1048576u);
    assert(nvg_pthread_attr_setschedpolicy(p,0)==0);      /* SCHED_OTHER */
    assert(nvg_pthread_attr_setinheritsched(p,1)==0);     /* PTHREAD_INHERIT_SCHED */
    assert(nvg_pthread_attr_setschedparam(p,&z)==0);
    assert(rd(p,1)==1048576u);                            /* stack size preserved */
    assert(nvg_pthread_attr_setschedparam(p,&one)==22);

    /* ---- 10. destroyed / zeroed blob has no magic -> EINVAL (22) ---- */
    assert(nvg_pthread_attr_destroy(p)==0);
    assert(rd(p,0)==0u);
    assert(nvg_pthread_attr_setschedparam(p,&z)==22);
    assert(nvg_pthread_attr_setschedparam(p,&one)==22);

    /* ---- 11. all-zero buffer (never initialised) -> EINVAL (22) ---- */
    memset(p,0,ATTR_BYTES);
    assert(nvg_pthread_attr_setschedparam(p,&z)==22);

    return 0;
}
