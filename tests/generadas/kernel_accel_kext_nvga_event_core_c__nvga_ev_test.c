// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvga_ev_test (kernel/accel/kext/nvga_event_core.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/accel/kext/nvga_event_core.c"

static struct nvga_ev E; static volatile uint32_t Wd[64]; static uint64_t V[60];
static struct nvga_ev_sem sm(int i){struct nvga_ev_sem s={(uint64_t)(uintptr_t)&V[i],0,0,0}; return s;}
static uint32_t bindn(int i,uint64_t v,uint64_t now){ V[i]=v; struct nvga_ev_sem s=sm(i); uint32_t st=0; int nw; assert(nvga_ev_bind(&E,100+i,&s,now,&st,&nw)==NVGA_EV_OK); return st;}
static void init(void){ memset((void*)Wd,0,sizeof Wd); nvga_ev_init(&E,Wd,64); }
#define S0 (E.slot[0])
#define AB NVGA_EV_ABANDON_NS
#define PR(i,v) ((uint64_t)(uint32_t)(v)<<32|(uint32_t)(i))
int main(void){ uint64_t e[8]; for(int i=0;i<8;i++) e[i]=NVGA_EV_EMPTY; assert(nvga_ev_test(e,Wd,64)==1);
 e[7]=PR(10,5); assert(!nvga_ev_test(e,Wd,64)); Wd[10]=4; assert(!nvga_ev_test(e,Wd,64)); Wd[10]=5; assert(nvga_ev_test(e,Wd,64)); Wd[10]=6; assert(nvga_ev_test(e,Wd,64));
 e[0]=PR(64,0); assert(!nvga_ev_test(e,Wd,64)); e[0]=PR(9,1); assert(!nvga_ev_test(e,Wd,64)); return 0;}
