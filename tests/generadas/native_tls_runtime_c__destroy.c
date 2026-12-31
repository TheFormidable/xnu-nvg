// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de destroy (native/tls_runtime.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/tls_runtime.c"

extern void (*malloc_logger)(uint32_t,uintptr_t,uintptr_t,uintptr_t,uintptr_t,uint32_t);
static void *freed[64];static int nf;
static void lg(uint32_t t,uintptr_t z,uintptr_t p,uintptr_t a,uintptr_t r,uint32_t s){if((t&4)&&!(t&2)&&p&&nf<64)freed[nf++]=(void*)p;}
static int has(void*p){for(int i=0;i<nf;i++)if(freed[i]==p)return 1;return 0;}
int main(void){
    struct thread_blocks *b=calloc(1,sizeof(*b));
    void *a=malloc(24),*c=malloc(40),*d=malloc(56);
    b->block[1]=a;b->block[2]=c;b->block[N]=d;
    malloc_logger=lg;destroy(NULL);assert(nf==0);destroy(b);malloc_logger=0;
    assert(has(a)&&has(c)&&has(d)&&has(b));assert(nf==4);
    return 0;}
