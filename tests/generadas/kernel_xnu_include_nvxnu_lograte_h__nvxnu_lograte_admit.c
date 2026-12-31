// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvxnu_lograte_admit (kernel/xnu/include/nvxnu_lograte.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/xnu/include/nvxnu_lograte.h"

int main(void){
 struct nvxnu_lograte r;memset(&r,0,sizeof r);unsigned n=9;
 unsigned long long t=5000000000ull;
 for(int i=0;i<200;i++){n=9;assert(nvxnu_lograte_admit(&r,"a",t,&n)==1&&n==0);}
 n=9;assert(!nvxnu_lograte_admit(&r,"a",t,&n)&&n==0&&r.dropped==1&&r.dropped_total==1);
 assert(!nvxnu_lograte_admit(&r,"a",t+999999999,&n)&&r.dropped==2&&r.dropped_total==2);
 assert(nvxnu_lograte_admit(&r,"Xid (a): 31",t+5,&n)&&n==2&&r.dropped==0&&r.xid_total==1&&r.xid_last==31&&r.xid_last_ns==t+5&&r.in_window==201);
 assert(!nvxnu_lograte_admit(&r,"a",t+6,&n));
 assert(nvxnu_lograte_admit(&r,"a",t+1000000000ull,&n)&&n==1&&r.in_window==1&&r.window_ns==t+1000000000ull&&r.dropped_total==3);
 assert(nvxnu_lograte_admit(&r,"a",10,&n)&&r.window_ns==10&&r.in_window==1);
 assert(nvxnu_lograte_admit(&r,"Xid (a): 0",20,&n)&&r.xid_total==2&&r.xid_last==0&&r.xid_last_ns==20&&r.window_ns==10&&r.in_window==2);
 return 0;}
