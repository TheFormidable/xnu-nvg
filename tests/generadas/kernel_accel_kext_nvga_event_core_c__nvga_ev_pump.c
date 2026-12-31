// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvga_ev_pump (kernel/accel/kext/nvga_event_core.c), escrita por Claude */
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
int main(void){ uint32_t adv[56]; int busy=9; uint64_t p; init(); assert(!nvga_ev_pump(&E,1,adv,&busy) && !busy && E.st.pumps==1);
 Wd[8]=50; bindn(0,1000,1); bindn(1,0,1);
 assert(!nvga_ev_pump(&E,2,adv,&busy) && !busy);
 nvga_ev_pair(&E,8,1010,100,&p); S0.armed=1; S0.armed_value=1005;
 V[0]=1004; assert(nvga_ev_pump(&E,200,adv,&busy)==1 && busy && adv[0]==8 && Wd[8]==54 && S0.armed==1 && S0.t_idle==200 && S0.base==1000 && S0.seen==1004);
 V[0]=1005; assert(nvga_ev_pump(&E,300,0,&busy)==1 && !S0.armed && Wd[8]==55 && E.st.advanced==2);
 V[0]=1001; assert(!nvga_ev_pump(&E,301,adv,&busy) && S0.seen==1005 && Wd[8]==55);
 assert(!nvga_ev_pump(&E,100+AB-1,adv,&busy) && busy && !E.st.abandoned);
 assert(nvga_ev_pump(&E,100+AB,adv,&busy)==1 && !busy && E.st.abandoned==1 && S0.given==1010 && Wd[8]==60 && S0.base==1000);
 assert(!nvga_ev_pump(&E,100+AB+1,adv,&busy) && !busy && Wd[8]==60);
 V[0]=1012; S0.waiters=1; assert(nvga_ev_pump(&E,7,adv,&busy)==1 && Wd[8]==62 && S0.base==1012 && S0.start==62 && S0.t_idle==7);
 S0.waiters=0; V[0]=1013; assert(nvga_ev_pump(&E,8,adv,&busy)==1 && S0.t_idle==7 && S0.base==1013 && Wd[8]==63);
 /* dos a la vez */
 V[0]=1014; V[1]=3; assert(nvga_ev_pump(&E,9,adv,&busy)==2 && adv[0]==8 && adv[1]==9 && Wd[9]==3);
 /* given por encima de seen: rebase espera */
 init(); bindn(0,10,1); nvga_ev_pair(&E,8,20,0,&p); nvga_ev_pump(&E,AB,adv,&busy); assert(Wd[8]==10 && S0.base==10);
 V[0]=15; assert(!nvga_ev_pump(&E,AB+1,adv,&busy) && !busy && Wd[8]==10 && S0.base==10);
 V[0]=20; nvga_ev_pump(&E,AB+2,adv,&busy); assert(S0.base==20 && S0.start==10); return 0;}
