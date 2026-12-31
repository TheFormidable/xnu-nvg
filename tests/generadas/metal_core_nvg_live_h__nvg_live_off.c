// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_live_off (metal/core/nvg_live.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/core/nvg_live.h"

static long long ms; static int exists,stats; static char last[200];
int clock_gettime(clockid_t c,struct timespec *t){ assert(c==CLOCK_MONOTONIC); t->tv_sec=ms/1000; t->tv_nsec=(ms%1000)*1000000; return 0; }
int stat(const char *p,struct stat *st){ stats++; snprintf(last,sizeof last,"%s",p); return exists?0:-1; }
int main(void){
 static struct nvg_live z; setenv("ZZ","0",1); ms=5000; assert(nvg_live_off(&z,"ZZ")==1); assert(stats==0); unsetenv("ZZ"); assert(nvg_live_off(&z,"ZZ")==1);
 static struct nvg_live l; unsetenv("NN"); ms=5500; exists=0; assert(nvg_live_off(&l,"NN")==0); assert(stats==1);
 assert(!strcmp(last,"/Users/Shared/xnu-nvg/live/NN=0"));
 exists=1; ms=6499; assert(nvg_live_off(&l,"NN")==0 && stats==1); ms=6500; assert(nvg_live_off(&l,"NN")==1 && stats==2);
 exists=0; ms=7499; assert(nvg_live_off(&l,"NN")==1); ms=7500; assert(nvg_live_off(&l,"NN")==0 && stats==3);
 setenv("NN","0",1); assert(nvg_live_off(&l,"NN")==0); /* env read once */
 static struct nvg_live m; setenv("MM","1",1); exists=0; assert(nvg_live_off(&m,"MM")==0);
 static struct nvg_live n; setenv("MM","",1); assert(nvg_live_off(&n,"MM")==0);
}
