// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvga_ev_unbind (kernel/accel/kext/nvga_event_core.c), escrita por Claude */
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
int main(void){ struct nvga_ev_release o[60]; uint64_t p; uint64_t I=NVGA_EV_IDLE_NS; init(); assert(!nvga_ev_unbind(&E,I*5,1,o,56));
 Wd[8]=50; bindn(0,10,100); S0.armed=1; S0.armed_value=33;
 assert(!nvga_ev_unbind(&E,100+I-1,0,o,56) && S0.state==NVGA_EV_BOUND);
 assert(!nvga_ev_unbind(&E,100+I,0,o,0));
 assert(nvga_ev_unbind(&E,100+I,0,o,56)==1 && o[0].sem_ref==100 && o[0].disarm==1 && o[0].value==33 && S0.state==NVGA_EV_FREE && !S0.sem_ref && E.st.unbinds==1 && !E.st.abandoned);
 bindn(0,10,0); S0.waiters=1; assert(!nvga_ev_unbind(&E,I*9,0,o,56)); S0.waiters=0; S0.arming=1; assert(!nvga_ev_unbind(&E,I*9,0,o,56));
 S0.arming=0; nvga_ev_pair(&E,8,14,0,&p); assert(!nvga_ev_unbind(&E,I*9,0,o,56));
 S0.waiters=1; assert(nvga_ev_unbind(&E,0,1,o,56)==1 && Wd[8]==54 && E.st.abandoned==1 && !o[0].disarm);
 bindn(0,10,0); bindn(1,10,0); bindn(2,10,0); assert(nvga_ev_unbind(&E,0,1,o,2)==2 && o[1].sem_ref==101 && E.slot[2].state==NVGA_EV_BOUND && E.st.abandoned==1 && Wd[8]==54);
 assert(nvga_ev_unbind(&E,0,1,o,5)==1 && o[0].sem_ref==102);
 /* palabra ya por delante: no retrocede */
 init(); Wd[8]=50; bindn(0,10,0); nvga_ev_pair(&E,8,14,0,&p); Wd[8]=60; assert(nvga_ev_unbind(&E,0,1,o,5)==1 && Wd[8]==60); return 0;}
