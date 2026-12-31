// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_clock_gettime (native/linux_runtime.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/linux_runtime.c"

static void cmp(int id,clockid_t c){struct timespec a,b; struct nvg_timespec o={-1,-1}; clock_gettime(c,&a); assert(nvg_clock_gettime(id,&o)==0); clock_gettime(c,&b);
 long long x=a.tv_sec*1000000000ll+a.tv_nsec,y=o.sec*1000000000ll+o.nsec,z=b.tv_sec*1000000000ll+b.tv_nsec; assert(x<=y&&y<=z && o.nsec>=0&&o.nsec<1000000000);}
int main(void){ int*e=nvg_errno_location(); struct nvg_timespec o={5,5};
 assert(nvg_clock_gettime(0,NULL)==-1 && *e==14);
 assert(nvg_clock_gettime(4,&o)==-1 && *e==22); assert(o.sec==5&&o.nsec==5); *e=0; assert(nvg_clock_gettime(-1,&o)==-1 && *e==22);
 volatile int k=0; for(int i=0;i<30000000;i++)k++;
 cmp(0,CLOCK_REALTIME); cmp(1,CLOCK_MONOTONIC); cmp(2,CLOCK_PROCESS_CPUTIME_ID); cmp(3,CLOCK_THREAD_CPUTIME_ID);
 return 0;}
