// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_rand_r (native/random_bridge.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/random_bridge.c"

static unsigned ref(unsigned *s){unsigned n=*s,r=0;for(int i=0;i<3;i++){n=n*1103515245u+12345u;unsigned v=(n/65536u)%(i?1024u:2048u);r=i?(r<<10)^v:v;}*s=n;return r;}
int main(void){
    unsigned seeds[]={0,1,2,12345,0x7fffffffu,0xffffffffu};
    for(int i=0;i<6;i++){unsigned a=seeds[i],b=seeds[i];
        for(int k=0;k<20;k++){int x=nvg_rand_r(&a);assert((unsigned)x==ref(&b)&&a==b&&x>=0);}}
    return 0;
}
