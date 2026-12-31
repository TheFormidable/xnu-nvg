// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvga_perf_take_util (kernel/accel/kext/nvga_fam_perf_core.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/accel/kext/nvga_fam_perf_core.c"

static struct nvga_perf_state S; static struct nvga_perf_util_raw r; static int lf;
static void rs(void){memset(&r,0,sizeof r); r.sample_bytes=776;}
static void put(int k,uint64_t t,uint32_t v){r.s[k].ts_ns=t; r.s[k].gr=v; r.s[k].fb=v+1; r.s[k].enc=v+2; r.s[k].dec=v+3;}
static uint32_t go(void){return nvga_perf_take_util(&S,&r,777,&lf);}
#define SEC 1000000000ull
int main(void){ nvga_perf_init(&S);
 rs(); r.status=1; assert(go()==NVGA_PERF_RM && !S.util_ok && S.util_why==NVGA_PERF_RM && lf==1 && S.util_reads==1);
 rs(); r.tracker=72; assert(go()==NVGA_PERF_BAD_RING); rs(); r.count=73; assert(go()==NVGA_PERF_BAD_RING);
 rs(); r.tracker=73; assert(go()==NVGA_PERF_BAD_RING); rs(); r.tracker=776; r.sample_bytes=0; assert(go()==NVGA_PERF_BAD_RING);
 rs(); r.tracker=776*72; assert(go()==NVGA_PERF_BAD_RING); rs(); r.tracker=776*3+1; assert(go()==NVGA_PERF_BAD_RING);
 rs(); r.count=72; assert(go()==NVGA_PERF_NO_SAMPLE && S.util_why==NVGA_PERF_NO_SAMPLE && !S.util_ok);
 rs(); r.tracker=776*3; put(2,5*SEC,100); put(1,5*SEC-1,201); assert(go()==0 && S.util_n==2 && S.gr==151 && S.fb==152 && S.enc==153 && S.dec==154 && S.util_fw_ts==5*SEC && S.util_host_ns==777 && S.util_ok);
 assert(nvga_perf_take_util(&S,&r,999,&lf)==NVGA_PERF_SAME_STAMP && S.util_ok && S.util_why==NVGA_PERF_SAME_STAMP && S.util_host_ns==777);
 /* anillo que da la vuelta; ventana y orden */
 rs(); put(71,10*SEC,9997); put(70,10*SEC,9997); put(69,9*SEC+1,9997); put(68,9*SEC,0); assert(go()==0 && S.util_n==3 && S.gr==9997 && S.dec==10000);
 rs(); r.tracker=5; put(4,20*SEC,30); put(3,20*SEC+1,90); put(2,20*SEC,90); assert(go()==0 && S.util_n==1 && S.gr==30);
 rs(); r.tracker=5; put(4,21*SEC,30); put(2,21*SEC,90); assert(go()==0 && S.util_n==1);
 rs(); for(int i=0;i<72;i++) put(i,100*SEC,6); assert(go()==0 && S.util_n==72 && S.gr==6 && S.dec==9);
 for(int f=0;f<4;f++){ rs(); r.tracker=1; put(0,300*SEC+f,5); uint32_t*p[4]={&r.s[0].gr,&r.s[0].fb,&r.s[0].enc,&r.s[0].dec}; *p[f]=10001; S.util_ok=1; assert(go()==NVGA_PERF_RANGE && !S.util_ok && S.util_why==NVGA_PERF_RANGE); }
 return 0;}
