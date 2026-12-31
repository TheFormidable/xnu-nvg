// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_present_tick (metal/core/nvg_present_tick.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/core/nvg_present_tick.h"

#include <sys/wait.h>
#include <stdlib.h>
/* notify, reloj y sleep simulados: nada sale del proceso */
static uint64_t T=5000000000ull, lim, slept, st_fps, st_last; static int regs,ngets,sets,fail; static char nfps[64];
uint64_t clock_gettime_nsec_np(clockid_t c){return T;}
int nanosleep(const struct timespec *a,struct timespec *b){ slept=a->tv_sec*1000000000ull+a->tv_nsec; T+=slept; return 0; }
uint32_t notify_register_check(const char *n,int *t){ regs++; int k=strstr(n,".limit")?1:strstr(n,".last")?3:2; if(k==2) snprintf(nfps,sizeof nfps,"%s",n); if(fail){*t=77;return 1;} *t=k; return 0; }
uint32_t notify_get_state(int t,uint64_t *v){ ngets++; assert(t==1); *v=lim; return 0; }
uint32_t notify_set_state(int t,uint64_t v){ sets++; assert(t==2||t==3); if(t==2) st_fps=v; else st_last=v; return 0; }
static int k;
static int tick(void){ slept=0; return nvg_present_tick(&k); }
static void frames(int n){ for(int i=0;i<n;i++){ T+=20000000; tick(); } }
static void child(int w){
 unsetenv("NVG_FPS_LIMIT"); unsetenv("NVG_FRAME_STATS"); setprogname("juego");
 if(w==0){ setprogname("Dock"); setenv("NVG_FPS_LIMIT","100",1); assert(tick()==0 && tick()==0 && !slept && !regs); }
 if(w==1){ uint64_t t0=T; lim=100; assert(tick()==100 && !slept); assert(tick()==100 && slept==10000000); assert(tick()==100 && slept==10000000);
   lim=50; assert(tick()==100); T=t0+999999999; assert(tick()==100); T=t0+1000000000; assert(tick()==50 && !slept); assert(tick()==50 && slept==20000000);
   T+=1100000000; lim=9; assert(tick()==0); T+=1100000000; lim=10; assert(tick()==10); T+=1100000000; lim=1000; assert(tick()==1000); T+=1100000000; lim=1001; assert(tick()==0);
   T+=1100000000; lim=0; assert(tick()==0); }
 if(w==2){ setenv("NVG_FPS_LIMIT","",1); lim=60; assert(tick()==60); }
 if(w==3){ fail=1; lim=60; assert(tick()==0 && ngets==0); T+=1100000000; assert(tick()==0 && ngets==0); fail=0; T+=1100000000; assert(tick()==60); }
 if(w==4){ setenv("NVG_FPS_LIMIT","=1,juego=1000",1); lim=60; assert(tick()==1000 && !ngets); }
 if(w==5){ setenv("NVG_FRAME_STATS","0",1); lim=0; tick(); setenv("NVG_FRAME_STATS","1",1); frames(200); assert(!sets && regs==1); }
 if(w==6){ setenv("NVG_FRAME_STATS","00",1); frames(200); assert(sets>=4); }
 if(w==7){ setenv("NVG_FRAME_STATS","1",1); frames(200); assert(sets>=4 && st_last==(uint64_t)getpid() && (st_fps&0xffff)==500);
   char n[64]; snprintf(n,sizeof n,"org.nvmetrics.nvg.fps.%d",(int)getpid()); assert(!strcmp(n,nfps)); assert(regs==3);
   int r=regs; frames(100); assert(regs==r);
   pid_t p=fork(); if(!p){ frames(100); assert(st_last==(uint64_t)getpid() && regs==r+2); _exit(0);} int s; waitpid(p,&s,0); assert(WIFEXITED(s)&&!WEXITSTATUS(s)); }
 if(w==8){ fail=1; frames(200); assert(!sets); }
}
int main(void){ for(int w=0;w<9;w++){ pid_t p=fork(); if(!p){ child(w); _exit(0);} int s; waitpid(p,&s,0); if(!(WIFEXITED(s)&&!WEXITSTATUS(s))){fprintf(stderr,"hijo %d %d\n",w,s); return 1;} } return 0; }
