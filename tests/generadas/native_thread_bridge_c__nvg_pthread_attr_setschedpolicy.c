// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_pthread_attr_setschedpolicy (native/thread_bridge.c), escrita por Qwen4 */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/thread_bridge.c"

#include <assert.h>
#include <errno.h>
#include <limits.h>
#include <stdint.h>
#include <string.h>

/* get_attr() lee 7 uint64 = 56 bytes = ATTR_BYTES */
#define T_WORDS 7
#define T_BYTES (T_WORDS * sizeof(uint64_t))

/* attr "sano": magic, stack por defecto, sin flags ni palabras reservadas */
static void t_fill(uint64_t *a){
    a[0]=ATTR_MAGIC;
    a[1]=DEFAULT_STACK;   /* 8*1024*1024 = 8388608 */
    a[2]=0;
    a[3]=0;
    a[4]=0;
    a[5]=0;
    a[6]=0;
}

static int t_same(const uint64_t *x,const uint64_t *y){
    return memcmp(x,y,T_BYTES)==0;
}

int main(void){
    uint64_t a[T_WORDS], snap[T_WORDS];

    /* --- Sanity del layout usado por la prueba (valores a mano) --- */
    assert(T_BYTES==56);
    assert(DEFAULT_STACK==8388608u);
    assert(ATTR_MAGIC==UINT64_C(0x4e56474154545231));

    /* --- 1) Puntero nulo: se rechaza antes de mirar la policy --- */
    assert(nvg_pthread_attr_setschedpolicy(NULL,0)==22);
    assert(nvg_pthread_attr_setschedpolicy(NULL,1)==22);
    assert(nvg_pthread_attr_setschedpolicy(NULL,-1)==22);

    /* --- 2) Caso normal: SCHED_OTHER (0) aceptado, attr intacto --- */
    t_fill(a);
    memcpy(snap,a,T_BYTES);
    assert(nvg_pthread_attr_setschedpolicy(a,0)==0);
    assert(t_same(snap,a));
    /* idempotente */
    assert(nvg_pthread_attr_setschedpolicy(a,0)==0);
    assert(t_same(snap,a));

    /* --- 3) Policies no ofrecidas: ENOTSUP (95), sin tocar el attr --- */
    {
        const int bad[]={1,2,3,4,-1,-2,INT_MAX,INT_MIN,0x0000ffff,0x80000000};
        for(unsigned i=0;i<sizeof(bad)/sizeof(bad[0]);i++){
            t_fill(a);
            memcpy(snap,a,T_BYTES);
            assert(nvg_pthread_attr_setschedpolicy(a,bad[i])==95);
            assert(t_same(snap,a));
        }
    }

    /* --- 4) Attr destruido / a cero: el magic no cuadra -> EINVAL (22) --- */
    {
        uint64_t z[T_WORDS];
        memset(z,0,T_BYTES);
        assert(nvg_pthread_attr_setschedpolicy(z,0)==22);
        assert(nvg_pthread_attr_setschedpolicy(z,1)==22);
    }
    {
        uint64_t p[T_WORDS];
        assert(nvg_pthread_attr_init(p)==0);
        assert(((uint64_t*)p)[1]==8388608u);
        assert(nvg_pthread_attr_setschedpolicy(p,0)==0);
        assert(nvg_pthread_attr_destroy(p)==0);
        /* tras destroy todo es 0: magic perdido */
        assert(nvg_pthread_attr_setschedpolicy(p,0)==22);
    }

    /* --- 5) Magic incorrecto -> 22 (aunque la policy sea mala) --- */
    t_fill(a); a[0]^=UINT64_C(1);
    assert(nvg_pthread_attr_setschedpolicy(a,0)==22);
    t_fill(a); a[0]=0;
    assert(nvg_pthread_attr_setschedpolicy(a,1)==22);
    t_fill(a); a[0]=ATTR_MAGIC-1;
    assert(nvg_pthread_attr_setschedpolicy(a,0)==22);

    /* --- 6) Campo a[2] (<=1 permitido) --- */
    t_fill(a); a[2]=1;
    assert(nvg_pthread_attr_setschedpolicy(a,0)==0);
    assert(a[2]==1);
    t_fill(a); a[2]=1;
    assert(nvg_pthread_attr_setschedpolicy(a,1)==95);
    t_fill(a); a[2]=2;
    assert(nvg_pthread_attr_setschedpolicy(a,0)==22);
    t_fill(a); a[2]=UINT64_C(0xffffffffffffffff);
    assert(nvg_pthread_attr_setschedpolicy(a,0)==22);

    /* --- 7) Palabras reservadas a[4..6] -> ENOTSUP (95) --- */
    t_fill(a); a[4]=1;
    assert(nvg_pthread_attr_setschedpolicy(a,0)==95);
    t_fill(a); a[5]=UINT64_C(1);
    assert(nvg_pthread_attr_setschedpolicy(a,0)==95);
    t_fill(a); a[6]=UINT64_C(0x8000000000000000);
    assert(nvg_pthread_attr_setschedpolicy(a,0)==95);
    /* a[3] (stack del llamante) NO es reservada: se acepta */
    t_fill(a); a[3]=UINT64_C(0x1234);
    assert(nvg_pthread_attr_setschedpolicy(a,0)==0);
    assert(a[3]==UINT64_C(0x1234));

    /* --- 8) Precedencia de errores: magic y a[2] ganan a las reservadas --- */
    t_fill(a); a[0]=0; a[4]=1;
    assert(nvg_pthread_attr_setschedpolicy(a,0)==22);
    t_fill(a); a[2]=3; a[6]=1;
    assert(nvg_pthread_attr_setschedpolicy(a,0)==22);

    /* --- 9) Interacción con setstacksize: la policy no pisa el tamaño --- */
    {
        uint64_t p[T_WORDS];
        assert(nvg_pthread_attr_init(p)==0);
        assert(nvg_pthread_attr_setstacksize(p,16384)==0);   /* minimo valido */
        assert(((uint64_t*)p)[1]==16384u);
        assert(nvg_pthread_attr_setschedpolicy(p,0)==0);
        assert(((uint64_t*)p)[1]==16384u);
        assert(nvg_pthread_attr_setschedpolicy(p,2)==95);
        assert(((uint64_t*)p)[1]==16384u);
        assert(nvg_pthread_attr_setstacksize(p,65536)==0);
        assert(((uint64_t*)p)[1]==65536u);
        assert(nvg_pthread_attr_setschedpolicy(p,0)==0);
        assert(((uint64_t*)p)[1]==65536u);
        assert(nvg_pthread_attr_destroy(p)==0);
    }

    /* --- 10) Un setstacksize fallido no invalida el attr --- */
    {
        uint64_t p[T_WORDS];
        assert(nvg_pthread_attr_init(p)==0);
        assert(nvg_pthread_attr_setstacksize(p,16383)==22);
        assert(((uint64_t*)p)[1]==8388608u);
        assert(nvg_pthread_attr_setschedpolicy(p,0)==0);
        assert(((uint64_t*)p)[1]==8388608u);
        assert(nvg_pthread_attr_destroy(p)==0);
    }

    /* --- 11) errno no se toca en ningun camino --- */
    t_fill(a);
    errno=0;
    assert(nvg_pthread_attr_setschedpolicy(a,0)==0);
    assert(errno==0);
    errno=0;
    assert(nvg_pthread_attr_setschedpolicy(a,1)==95);
    assert(errno==0);
    errno=0;
    assert(nvg_pthread_attr_setschedpolicy(NULL,0)==22);
    assert(errno==0);

    return 0;
}
