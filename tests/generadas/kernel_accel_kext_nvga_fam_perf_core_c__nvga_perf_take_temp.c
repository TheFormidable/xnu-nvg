// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvga_perf_take_temp (kernel/accel/kext/nvga_fam_perf_core.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/accel/kext/nvga_fam_perf_core.c"

static struct nvga_perf_state S; static struct nvga_perf_therm_read r; static int lf;
static void rs(int32_t c){memset(&r,0,sizeof r); r.successful=1; r.reading.executed=1; r.reading.a=3; r.reading.b=(uint32_t)c;}
static uint32_t go(void){return nvga_perf_take_temp(&S,&r,3,&lf);}
int main(void){ nvga_perf_init(&S); rs(50); assert(go()==NVGA_PERF_OK && S.temp_ok==1 && S.temp_c==50 && S.temp_reads==1 && !lf && S.temp_why==0);
 r.status=5; assert(go()==NVGA_PERF_RM && !S.temp_ok && S.temp_why==NVGA_PERF_RM && lf==1 && S.temp_fails==1 && S.temp_c==50);
 rs(50); r.successful=0; assert(go()==NVGA_PERF_NOT_RUN && !lf && S.temp_fails==2);
 rs(50); r.reading.executed=0; assert(go()==NVGA_PERF_NOT_RUN); rs(50); r.reading.a=2; assert(go()==NVGA_PERF_MISMATCH);
 rs(0); assert(go()==NVGA_PERF_RANGE); rs(126); assert(go()==NVGA_PERF_RANGE); rs(-5); assert(go()==NVGA_PERF_RANGE && S.temp_c==50);
 rs(1); assert(go()==0 && S.temp_c==1 && !S.temp_fails); rs(125); assert(go()==0 && S.temp_c==125 && S.temp_reads==10); return 0;}
