// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvga_ev_bind (kernel/accel/kext/nvga_event_core.c), escrita por Claude */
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
int main(void){ uint32_t st=0; int nw=5; init(); struct nvga_ev_sem s=sm(0), z={0,0,0,0};
 assert(nvga_ev_bind(&E,0,&s,1,&st,&nw)==NVGA_EV_INVALID && nw==0);
 assert(nvga_ev_bind(&E,1,0,1,&st,&nw)==NVGA_EV_INVALID); assert(nvga_ev_bind(&E,1,&z,1,&st,&nw)==NVGA_EV_INVALID);
 Wd[8]=77; V[0]=1000; S0.waiters=9;
 assert(nvga_ev_bind(&E,5,&s,42,&st,&nw)==NVGA_EV_OK && st==8 && nw==1 && E.st.binds==1);
 assert(S0.state==NVGA_EV_BOUND && S0.sem_ref==5 && S0.sem.map==s.map && S0.base==1000 && S0.start==77 && S0.pending==1000 && S0.seen==1000 && S0.t_idle==42 && !S0.waiters);
 assert(nvga_ev_bind(&E,5,&s,50,&st,&nw)==NVGA_EV_OK && st==8 && nw==0 && E.st.binds==1);
 assert(bindn(1,3,1)==9);
 for(int i=2;i<56;i++) assert(bindn(i,1,1)==8u+i);
 assert(nvga_ev_bind(&E,999,&s,1,&st,&nw)==NVGA_EV_LIMIT && !nw && E.st.refused_slots==1);
 assert(nvga_ev_bind(&E,101,&s,1,&st,&nw)==NVGA_EV_OK && st==9);
 S0.state=NVGA_EV_FREE; E.slot[3].state=NVGA_EV_FREE; assert(nvga_ev_bind(&E,999,&s,1,&st,&nw)==NVGA_EV_OK && st==8);
 init(); E.nwords=9; assert(bindn(0,1,1)==8); assert(nvga_ev_bind(&E,6,&s,1,&st,&nw)==NVGA_EV_LIMIT);
 init(); S0.state=NVGA_EV_FREE; S0.sem_ref=5; assert(nvga_ev_bind(&E,5,&s,1,&st,&nw)==NVGA_EV_OK && nw==1); return 0;}
