// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvga_ev_pair (kernel/accel/kext/nvga_event_core.c), escrita por Claude */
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
int main(void){ uint64_t p=0; init(); Wd[8]=50; assert(nvga_ev_pair(&E,8,1,1,&p)==NVGA_EV_INVALID); assert(nvga_ev_pair(&E,7,1,1,&p)==NVGA_EV_INVALID);
 bindn(0,1000,1);
 assert(nvga_ev_pair(&E,8,1000+NVGA_EV_FAR,5,&p)==NVGA_EV_LIMIT && E.st.refused_far==1 && !E.st.pairs && !p && S0.pending==1000);
 assert(nvga_ev_pair(&E,8,999+NVGA_EV_FAR,5,&p)==NVGA_EV_OK);
 S0.pending=1000;
 assert(nvga_ev_pair(&E,8,1003,10,&p)==NVGA_EV_OK && p==((uint64_t)53<<32|8) && S0.pending==1003 && S0.t_pending==10 && S0.t_idle==10);
 assert(nvga_ev_pair(&E,8,1005,20,&p)==NVGA_EV_OK && S0.pending==1005 && S0.t_pending==10 && S0.t_idle==20);
 assert(nvga_ev_pair(&E,8,1002,30,&p)==NVGA_EV_OK && p==((uint64_t)52<<32|8) && S0.pending==1005);
 assert(nvga_ev_pair(&E,8,5,31,&p)==NVGA_EV_OK && p==((uint64_t)50<<32|8));
 assert(nvga_ev_pair(&E,8,1000,31,&p)==NVGA_EV_OK && p==((uint64_t)50<<32|8));
 assert(E.st.pairs==6); return 0;}
