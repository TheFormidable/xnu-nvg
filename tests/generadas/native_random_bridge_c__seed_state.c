// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de seed_state (native/random_bridge.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/random_bridge.c"

static void chk(unsigned s){
    uint32_t r[31];unsigned f=3,b=0,u=s?s:1;
    r[0]=u;long long w=(int32_t)u;
    for(int i=1;i<31;i++){w=(16807*w)%2147483647;if(w<0)w+=2147483647;r[i]=(uint32_t)w;}
    for(int i=0;i<310;i++){r[f]+=r[b];f=(f+1)%31;b=(b+1)%31;}
    initialized=0;seed_state(s);
    assert(initialized==1&&front==f&&rear==b);
    assert(!memcmp(r,state,sizeof r));
}
int main(void){
    unsigned v[]={0,1,2,12345,127773,2147483646u,2147483647u,2147483648u,2147483649u,4294967295u};
    for(int i=0;i<10;i++)chk(v[i]);
    seed_state(1);assert(step()==1804289383u);assert(step()==846930886u);assert(step()==1681692777u);
    return 0;
}
