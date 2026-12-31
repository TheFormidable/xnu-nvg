// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de kind_static (native/pthread_bridge.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/pthread_bridge.c"

int main(void){
    unsigned char o[GUEST_SIZE+8];int32_t v[]={0,1,2,3,-1};
    for(int i=0;i<5;i++){memset(o,0,sizeof o);memcpy(o+16,&v[i],4);assert(kind_static(o)==(i<3?v[i]:-1));}
    for(int i=0;i<GUEST_SIZE;i++){if(i>=16&&i<20)continue;memset(o,0,sizeof o);o[i]=1;assert(kind_static(o)==-1);}
    memset(o,0,sizeof o);o[GUEST_SIZE]=1;assert(kind_static(o)==0);
    return 0;}
