// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de site_del (native/linux_runtime.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/linux_runtime.c"

static unsigned home(void*p){return (unsigned)(((uintptr_t)p>>4)*2654435761u)%SITE_MAX;}
/* puntero falso cuya ranura inicial es h; k distingue colisiones */
static void*pf(unsigned h,unsigned k){for(uintptr_t x=0;x<65536;x++){void*p=(void*)((x+65536*(uintptr_t)(k+1))<<4);if(home(p)==h)return p;}abort();}
static int count(void){int n=0;for(unsigned i=0;i<SITE_MAX;i++)if(sites[i].p)n++;return n;}
static void check(void){ /* toda entrada se alcanza sondeando desde su ranura */
    for(unsigned i=0;i<SITE_MAX;i++)if(sites[i].p){unsigned j=home(sites[i].p);while(j!=i){assert(sites[j].p);j=(j+1)%SITE_MAX;}}}
static int has(void*p){int n=0;for(unsigned i=0;i<SITE_MAX;i++)if(sites[i].p==p)n++;return n;}
int main(void){
    nvg_guest_heap_mark(1);
    void*a=pf(65534,0),*b=pf(65534,1),*c=pf(65535,0),*d=pf(0,0),*e=pf(3,0);
    site_add(a,1);site_add(b,2);site_add(c,3);site_add(d,4);site_add(e,5);
    site_del(NULL);site_del(pf(100,0));assert(count()==5);
    __atomic_store_n(&site_on,0,__ATOMIC_RELAXED);site_del(a);assert(has(a));__atomic_store_n(&site_on,1,__ATOMIC_RELAXED);
    site_del(a);assert(!has(a)&&has(b)&&has(c)&&has(d)&&has(e)&&count()==4);check();
    site_del(c);assert(!has(c)&&has(b)&&has(d)&&has(e));check();
    unsigned hs[]={65532,65533,65534,65535,0,1,2,3};
    srand(1);
    for(int t=0;t<300;t++){
        nvg_guest_heap_mark(1);void*v[10];int n=3+rand()%8;
        for(int i=0;i<n;i++){v[i]=pf(hs[rand()%8],i);site_add(v[i],i);}
        for(int m=n;m>0;m--){int k=rand()%m;site_del(v[k]);assert(!has(v[k]));v[k]=v[m-1];
            for(int i=0;i<m-1;i++)assert(has(v[i])==1);check();assert(count()==m-1);}
    }
    return 0;}
