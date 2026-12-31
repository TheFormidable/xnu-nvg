// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvga_ev_merge (kernel/accel/kext/nvga_event_core.c), escrita por Claude */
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
#include <sys/mman.h>
#define PR(i,v) ((uint64_t)(uint32_t)(v)<<32|(uint32_t)(i))
int main(void){ uint64_t e[9]; for(int i=0;i<8;i++) e[i]=NVGA_EV_EMPTY;
 assert(!nvga_ev_merge(e,PR(8,5),Wd,64) && e[0]==PR(8,5));
 assert(!nvga_ev_merge(e,PR(9,5),Wd,64) && e[1]==PR(9,5));
 assert(!nvga_ev_merge(e,PR(9,7),Wd,64) && e[1]==PR(9,7) && e[2]==NVGA_EV_EMPTY);
 assert(!nvga_ev_merge(e,PR(9,6),Wd,64) && e[1]==PR(9,7));
 for(int i=2;i<8;i++) assert(!nvga_ev_merge(e,PR(8+i,5),Wd,64) && e[i]==PR(8+i,5));
 e[8]=PR(30,1); assert(nvga_ev_merge(e,PR(30,5),Wd,64)==NVGA_EV_LIMIT && e[8]==PR(30,1));
 e[8]=NVGA_EV_EMPTY; assert(nvga_ev_merge(e,PR(30,5),Wd,64)==NVGA_EV_LIMIT && e[8]==NVGA_EV_EMPTY);
 Wd[40]=9; e[8]=PR(40,1); assert(nvga_ev_merge(e,PR(30,5),Wd,64)==NVGA_EV_LIMIT && e[8]==PR(40,1));
 /* mismo valor: no se escribe */
 uint64_t *q=mmap(0,16384,PROT_READ|PROT_WRITE,MAP_ANON|MAP_PRIVATE,-1,0); assert(q!=MAP_FAILED); memcpy(q,e,64); assert(!mprotect(q,16384,PROT_READ));
 assert(!nvga_ev_merge(q,PR(9,7),Wd,64));
 Wd[11]=5; Wd[13]=9; assert(!nvga_ev_merge(e,PR(30,5),Wd,64) && e[3]==PR(30,5) && e[5]==PR(13,5));
 assert(!nvga_ev_merge(e,PR(31,5),Wd,64) && e[5]==PR(31,5)); return 0;}
