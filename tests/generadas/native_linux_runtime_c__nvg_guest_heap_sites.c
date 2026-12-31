// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_guest_heap_sites (native/linux_runtime.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/linux_runtime.c"

int main(void){
    nvg_guest_heap_mark(0);uintptr_t pcs[4];size_t sz[4];uintptr_t st[4*SITE_DEPTH];
    assert(nvg_guest_heap_sites(pcs,sz,st,4)==0);
    int ix[3]={0,7,SITE_MAX-1};
    for(int i=0;i<3;i++){sites[ix[i]].p=(void*)(uintptr_t)(16*(i+1));sites[ix[i]].pc=100+i;sites[ix[i]].size=200+i;for(int k=0;k<SITE_DEPTH;k++)sites[ix[i]].stack[k]=1000*i+k;}
    assert(nvg_guest_heap_sites(pcs,sz,st,4)==3);
    for(int i=0;i<3;i++){assert(pcs[i]==100+i&&sz[i]==200+i);for(int k=0;k<SITE_DEPTH;k++)assert(st[i*SITE_DEPTH+k]==1000*i+k);}
    pcs[2]=0;assert(nvg_guest_heap_sites(pcs,sz,NULL,2)==2&&pcs[2]==0);
    assert(nvg_guest_heap_sites(pcs,sz,st,0)==0);
    assert(pthread_mutex_trylock(&site_lock)==0);
    return 0;}
