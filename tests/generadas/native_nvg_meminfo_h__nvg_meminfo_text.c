// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_meminfo_text (native/nvg_meminfo.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/nvg_meminfo.h"

static uint64_t MEM;static int memrc,swrc;static kern_return_t KR;static vm_statistics64_data_t V;
int sysctlbyname(const char*n,void*o,size_t*l,void*np,size_t nl){
    if(!strcmp(n,"hw.memsize")){assert(*l==8);*(uint64_t*)o=MEM;return memrc;}
    assert(!strcmp(n,"vm.swapusage"));struct xsw_usage*s=o;assert(*l==sizeof*s);if(swrc)return -1;s->xsu_total=8192;s->xsu_avail=4096;return 0;}
kern_return_t host_statistics64(host_t h,host_flavor_t f,host_info64_t o,mach_msg_type_number_t*c){assert(f==HOST_VM_INFO64&&*c==HOST_VM_INFO64_COUNT);memcpy(o,&V,sizeof V);return KR;}
static void get(uint64_t*F,uint64_t*A,uint64_t*ST,uint64_t*SF){char b[512];int w=nvg_meminfo_text(b,sizeof b);assert(w>0&&w==(int)strlen(b));unsigned long long T,f,a,s,sf;
    assert(sscanf(b,"MemTotal: %llu kB\nMemFree: %llu kB\nMemAvailable: %llu kB\nSwapTotal: %llu kB\nSwapFree: %llu kB\n",&T,&f,&a,&s,&sf)==5&&T==MEM>>10);*F=f;*A=a;*ST=s;*SF=sf;}
int main(void){
    uint64_t pg=vm_kernel_page_size,k=pg>>10,F,A,S,SF;char b[512];
    MEM=pg*1000;V.free_count=10;V.inactive_count=20;V.purgeable_count=5;
    get(&F,&A,&S,&SF);assert(F==10*k&&A==35*k&&S==8&&SF==4);
    V.inactive_count=5000;get(&F,&A,&S,&SF);assert(F==10*k&&A==1000*k);
    V.free_count=2000;get(&F,&A,&S,&SF);assert(F==1000*k&&A==1000*k);
    swrc=1;get(&F,&A,&S,&SF);assert(S==0&&SF==0);swrc=0;
    int w=nvg_meminfo_text(b,sizeof b);assert(nvg_meminfo_text(b,w+1)==w&&nvg_meminfo_text(b,w)==-1&&nvg_meminfo_text(b,10)==-1);
    memrc=-1;assert(nvg_meminfo_text(b,sizeof b)==-1);memrc=0;
    KR=KERN_FAILURE;assert(nvg_meminfo_text(b,sizeof b)==-1);KR=0;
    MEM=0;assert(nvg_meminfo_text(b,sizeof b)==-1);
    return 0;}
