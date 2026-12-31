// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvga_ev_waiter (kernel/accel/kext/nvga_event_core.c), escrita por Claude */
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
int main(void){ init(); nvga_ev_waiter(&E,8,1,5); assert(!S0.waiters && !S0.t_idle); nvga_ev_waiter(&E,3,1,5); nvga_ev_waiter(&E,100,1,5);
 bindn(0,1,1); nvga_ev_waiter(&E,8,-1,2); assert(!S0.waiters && S0.t_idle==2);
 nvga_ev_waiter(&E,8,1,3); nvga_ev_waiter(&E,8,1,4); assert(S0.waiters==2 && S0.t_idle==4);
 nvga_ev_waiter(&E,8,-1,6); assert(S0.waiters==1 && S0.t_idle==6); nvga_ev_waiter(&E,8,0,7); assert(S0.waiters==0); return 0;}
