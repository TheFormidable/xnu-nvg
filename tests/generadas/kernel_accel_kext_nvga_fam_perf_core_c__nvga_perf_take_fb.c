// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvga_perf_take_fb (kernel/accel/kext/nvga_fam_perf_core.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/accel/kext/nvga_fam_perf_core.c"

static struct nvga_perf_state S; static struct nvga_perf_fb_raw r; static int lf;
static void rs(uint32_t t,uint32_t h,uint32_t f){memset(&r,0,sizeof r); r.index[0]=8; r.index[1]=9; r.index[2]=0x16; r.kib[0]=t; r.kib[1]=h; r.kib[2]=f;}
static uint32_t go(void){return nvga_perf_take_fb(&S,&r,&lf);}
int main(void){ nvga_perf_init(&S); rs(100,90,30); assert(go()==0 && S.vram_ok && S.vram_used==60*1024 && S.vram_free==30*1024 && S.vram_reads==1 && !S.vram_why);
 r.status=1; assert(go()==NVGA_PERF_RM && !S.vram_ok && S.vram_why==NVGA_PERF_RM && lf && S.vram_fails==1);
 for(int i=0;i<3;i++){ rs(100,90,30); r.index[i]++; assert(go()==NVGA_PERF_MISMATCH); }
 rs(0,0,0); assert(go()==NVGA_PERF_RANGE); rs(0,90,0); assert(go()==NVGA_PERF_RANGE); rs(100,0,0); assert(go()==NVGA_PERF_RANGE);
 rs(100,101,0); assert(go()==NVGA_PERF_RANGE); rs(100,90,91); assert(go()==NVGA_PERF_RANGE);
 rs(100,100,100); assert(go()==0 && !S.vram_used && S.vram_free==100*1024);
 rs(0xffffffffu,0xffffffffu,0); assert(go()==0 && S.vram_used==(uint64_t)0xffffffffu*1024); return 0;}
