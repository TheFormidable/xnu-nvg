// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de site_add (native/linux_runtime.c), escrita por Claude */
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
__attribute__((noinline)) static void add_stack(void*p){
    volatile uintptr_t a[12];
    a[0]=0x123400000000ull;a[1]=0x123400000010ull;a[2]=0x123400001000ull;a[3]=0x1233ffffffffull;
    for(int i=4;i<12;i++)a[i]=0x123400000100ull+i;
    site_add(p,0x123400000010ull);
    (void)a[0];
}
__attribute__((noinline)) static void deep(void*p){volatile char pad[16384];memset((void*)pad,0,sizeof pad);add_stack(p);(void)pad[0];}
int main(void){
    void*q=malloc(100);
    site_add(q,1);assert(count()==0);           /* apagado */
    nvg_guest_heap_mark(1);
    site_add(NULL,1);assert(count()==0);
    site_add(q,77);assert(sites[home(q)].p==q&&sites[home(q)].pc==77&&sites[home(q)].size==malloc_size(q));
    for(int i=0;i<SITE_DEPTH;i++)assert(sites[home(q)].stack[i]==0); /* sin rango de código */
    nvg_guest_heap_mark(1);
    site_add(pf(65535,0),1);site_add(pf(65535,1),2);
    assert(sites[65535].p==pf(65535,0)&&sites[0].p==pf(65535,1)&&sites[0].pc==2);
    nvg_guest_heap_range(0x123400000000ull,0x123400001000ull);
    void*r=(void*)0x512340;deep(r);
    uintptr_t*s=sites[home(r)].stack;assert(sites[home(r)].p==r);
    int lo=0;for(int i=0;i<SITE_DEPTH;i++){assert(s[i]>=0x123400000000ull&&s[i]<0x123400001000ull);assert(s[i]!=0x123400000010ull);if(s[i]==0x123400000000ull)lo=1;}
    assert(lo);
    return 0;}
