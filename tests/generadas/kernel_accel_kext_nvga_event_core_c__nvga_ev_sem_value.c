// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvga_ev_sem_value (kernel/accel/kext/nvga_event_core.c), escrita por Claude */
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
int main(void){ static uint64_t q[4]; static uint32_t l[4]; struct nvga_ev_sem s={(uintptr_t)q,0,8,0};
 q[1]=0x123456789aull; assert(nvga_ev_sem_value(&s)==0x123456789aull);
 struct nvga_ev_sem t={(uintptr_t)l,(uintptr_t)q,4,16};
 q[2]=0x500000010ull; l[1]=0x10; assert(nvga_ev_sem_value(&t)==0x500000010ull);
 l[1]=0x8; assert(nvga_ev_sem_value(&t)==0x500000008ull);
 l[1]=0x11; assert(nvga_ev_sem_value(&t)==0x400000011ull);
 l[1]=0xffffffffu; assert(nvga_ev_sem_value(&t)==0x4ffffffffull); return 0;}
