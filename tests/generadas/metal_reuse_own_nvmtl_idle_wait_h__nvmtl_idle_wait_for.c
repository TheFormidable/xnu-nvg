// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvmtl_idle_wait_for (metal/reuse-own/nvmtl_idle_wait.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/reuse-own/nvmtl_idle_wait.h"

#include <unistd.h>
static nvmtl_idle_waitq q=NVMTL_IDLE_WAITQ_INIT; static int refs;
static void *rel(void *a){ usleep(20000); assert(q.waiters==1); if(a) assert(q.unlisted==1); else assert(q.watch[0]==&refs);
 if(!nvmtl_idle_add(&refs,-1)) nvmtl_idle_settled(&q,&refs); return 0; }
static void clean(void){ assert(q.waiters==0 && q.unlisted==0); for(int i=0;i<8;i++) assert(!q.watch[i]); assert(!pthread_mutex_trylock(&q.lock)); pthread_mutex_unlock(&q.lock); }
int main(void){ int s=7; pthread_t t; alarm(10);
 assert(nvmtl_idle_wait_for(&q,&refs,0,0,0,&s)==0 && s==0); clean();
 assert(nvmtl_idle_wait_for(&q,&refs,0,0,0,0)==0);
 refs=-1; s=7; assert(nvmtl_idle_wait_for(&q,&refs,1,0,0,&s)==0 && s==0);
 refs=1; uint64_t st=nvmtl_idle_now_ns(); assert(nvmtl_idle_wait_for(&q,&refs,0,st,30000000,&s)==1 && s==1);
 uint64_t d=nvmtl_idle_now_ns()-st; assert(d>30000000 && d<80000000); clean();
 st=nvmtl_idle_now_ns(); assert(nvmtl_idle_wait_for(&q,&refs,0,st,250000000,0)==1); d=nvmtl_idle_now_ns()-st; assert(d>250000000&&d<330000000);
 s=7; assert(nvmtl_idle_wait_for(&q,&refs,0,nvmtl_idle_now_ns()-1000000000ull,1000,&s)==1 && s==0); clean();
 refs=1; pthread_create(&t,0,rel,0); st=nvmtl_idle_now_ns(); assert(nvmtl_idle_wait_for(&q,&refs,0,st,5000000000ull,&s)==0 && s==1);
 assert(nvmtl_idle_now_ns()-st<80000000); pthread_join(t,0); clean();
 int other[8]; for(int i=0;i<8;i++) q.watch[i]=&other[i];
 refs=1; pthread_create(&t,0,rel,(void*)1); st=nvmtl_idle_now_ns(); assert(nvmtl_idle_wait_for(&q,&refs,0,st,5000000000ull,&s)==0);
 assert(nvmtl_idle_now_ns()-st<80000000); pthread_join(t,0);
 assert(q.unlisted==0 && q.waiters==0); for(int i=0;i<8;i++) assert(q.watch[i]==&other[i]);
 memset(q.watch,0,sizeof q.watch); q.watch[0]=&other[0]; refs=1; assert(nvmtl_idle_wait_for(&q,&refs,0,nvmtl_idle_now_ns(),1000000,0)==1);
 assert(q.watch[0]==&other[0] && !q.watch[1]); return 0; }
