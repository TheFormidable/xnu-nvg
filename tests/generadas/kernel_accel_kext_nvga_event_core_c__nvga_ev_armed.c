// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvga_ev_armed (kernel/accel/kext/nvga_event_core.c), escrita por Claude */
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
int main(void){ init(); nvga_ev_armed(&E,8,5,1); assert(!S0.armed && !E.st.arms); nvga_ev_armed(&E,2,5,1);
 bindn(0,10,1); S0.arming=1; nvga_ev_armed(&E,8,20,1); assert(!S0.arming && S0.armed==1 && S0.armed_value==20 && E.st.arms==1 && !E.st.arm_failed);
 S0.arming=1; nvga_ev_armed(&E,8,30,0); assert(!S0.arming && S0.armed_value==20 && E.st.arm_failed==1 && E.st.arms==1);
 nvga_ev_armed(&E,8,10,0); nvga_ev_armed(&E,8,9,0); assert(E.st.arm_failed==1);
 nvga_ev_armed(&E,8,11,0); assert(E.st.arm_failed==2); return 0;}
