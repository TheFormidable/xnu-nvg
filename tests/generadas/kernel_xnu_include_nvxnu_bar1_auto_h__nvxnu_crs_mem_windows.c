// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvxnu_crs_mem_windows (kernel/xnu/include/nvxnu_bar1_auto.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/xnu/include/nvxnu_bar1_auto.h"

#include <sys/mman.h>
#include <unistd.h>

static uint8_t b[512];static unsigned L;
static void le(uint8_t*p,uint64_t v,int n){for(int i=0;i<n;i++)p[i]=v>>(8*i);}
static void Q(int type,unsigned l,uint64_t mn,uint64_t mx){uint8_t*p=b+L;p[0]=0x8a;le(p+1,l,2);p[3]=type;le(p+14,mn,8);le(p+22,mx,8);L+=3+l;}
static void D(int type,unsigned l,uint32_t mn,uint32_t mx){uint8_t*p=b+L;p[0]=0x87;le(p+1,l,2);p[3]=type;le(p+10,mn,4);le(p+14,mx,4);L+=3+l;}
static void R(void){memset(b,0,sizeof b);L=0;}
int main(void){
 struct nvxnu_win o[4];
 assert(nvxnu_crs_mem_windows(NULL,10,o,4)==0);
 R();Q(0,43,0x1122334455667788ull,0x99aabbccddeeff00ull);D(0,23,0x11223344,0x55667788);
 assert(nvxnu_crs_mem_windows(b,L,o,4)==2);
 assert(o[0].min==0x1122334455667788ull&&o[0].max==0x99aabbccddeeff00ull&&o[1].min==0x11223344&&o[1].max==0x55667788);
 assert(nvxnu_crs_mem_windows(b,0,o,4)==0);
 memset(o,0,sizeof o);assert(nvxnu_crs_mem_windows(b,L,o,1)==1&&o[1].min==0);
 assert(nvxnu_crs_mem_windows(b,L,o,0)==0);
 assert(nvxnu_crs_mem_windows(b,L-1,o,4)==1);
 assert(nvxnu_crs_mem_windows(b,2,o,4)==0);
 R();Q(1,43,1,2);D(1,23,1,2);assert(nvxnu_crs_mem_windows(b,L,o,4)==0);
 R();Q(0,42,1,2);D(0,22,1,2);assert(nvxnu_crs_mem_windows(b,L,o,4)==0);
 R();Q(0,43,5,4);D(0,23,5,4);assert(nvxnu_crs_mem_windows(b,L,o,4)==0);
 R();Q(0,43,5,5);D(0,23,6,6);assert(nvxnu_crs_mem_windows(b,L,o,4)==2);
 R();Q(0,43,1,2);Q(0,43,3,4);assert(nvxnu_crs_mem_windows(b,L,o,1)==1&&o[0].min==1);
 R();D(0,23,1,2);D(0,23,3,4);assert(nvxnu_crs_mem_windows(b,L,o,1)==1&&o[0].min==1);
 /* items pequeños */
 R();b[0]=0x22;L=3;Q(0,43,7,8);assert(nvxnu_crs_mem_windows(b,L,o,4)==1&&o[0].min==7);
 R();b[0]=0x79;L=2;Q(0,43,7,8);assert(nvxnu_crs_mem_windows(b,L,o,4)==0);
 /* otro descriptor grande se salta */
 R();b[0]=0x86;b[1]=9;L=12;D(0,23,7,8);assert(nvxnu_crs_mem_windows(b,L,o,4)==1&&o[0].max==8);
 R();b[0]=0x86;b[1]=0;b[2]=1;L=3+256;D(0,23,7,8);assert(nvxnu_crs_mem_windows(b,L,o,4)==1);
 long pg=sysconf(_SC_PAGESIZE);uint8_t*m=mmap(0,2*pg,3,MAP_PRIVATE|MAP_ANON,-1,0);assert(m!=MAP_FAILED);assert(!mprotect(m+pg,pg,PROT_NONE));
 /* nunca se lee fuera del buffer */
 for(unsigned n=0;n<=4;n++){uint8_t*g=m+pg-n;memset(g,0,n);assert(nvxnu_crs_mem_windows(g,n,o,4)==0);}
 {uint8_t*g=m+pg-1;g[0]=0x8a;assert(nvxnu_crs_mem_windows(g,1,o,4)==0);}
 {uint8_t*g=m+pg-2;g[0]=0x8a;g[1]=43;assert(nvxnu_crs_mem_windows(g,2,o,4)==0);}
 R();b[0]=0x0f;L=8;D(0,23,7,8);assert(nvxnu_crs_mem_windows(b,L,o,4)==1);
 R();b[0]=0x7f;L=8;D(0,23,7,8);assert(nvxnu_crs_mem_windows(b,L,o,4)==0);
 R();b[0]=0x39;L=2;D(0,23,7,8);assert(nvxnu_crs_mem_windows(b,L,o,4)==1);
 return 0;}
