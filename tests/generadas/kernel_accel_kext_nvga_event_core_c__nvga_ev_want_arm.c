// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvga_ev_want_arm (kernel/accel/kext/nvga_event_core.c), escrita por Claude */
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
int main(void){ struct nvga_ev_arm o[60]; uint64_t p; init(); assert(!nvga_ev_want_arm(&E,o,56));
 for(int i=0;i<4;i++){ bindn(i,10,1); nvga_ev_pair(&E,8+i,20+i,1,&p); E.slot[i].waiters=1; }
 E.slot[1].waiters=0; E.slot[2].arming=1; E.slot[3].seen=23;
 assert(nvga_ev_want_arm(&E,o,56)==1 && o[0].stamp==8 && o[0].sem_ref==100 && o[0].value==20 && S0.arming==1);
 assert(!nvga_ev_want_arm(&E,o,56));
 S0.arming=0; S0.armed=1; S0.armed_value=20; assert(!nvga_ev_want_arm(&E,o,56));
 S0.armed_value=21; assert(!nvga_ev_want_arm(&E,o,56));
 S0.armed_value=19; assert(nvga_ev_want_arm(&E,o,56)==1);
 S0.arming=0; S0.armed=0; E.slot[1].waiters=1; E.slot[2].arming=0;
 assert(nvga_ev_want_arm(&E,o,0)==0 && !S0.arming);
 assert(nvga_ev_want_arm(&E,o,2)==2 && o[1].stamp==9 && o[1].value==21 && !E.slot[2].arming);
 assert(nvga_ev_want_arm(&E,o,5)==1 && o[0].stamp==10);
 S0.arming=0; S0.state=NVGA_EV_FREE; assert(!nvga_ev_want_arm(&E,o,5)); return 0;}
