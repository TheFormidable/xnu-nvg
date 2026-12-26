// SPDX-License-Identifier: GPL-3.0-only
// CPU runtime: one threadgroup at a time, a fiber per thread
#include <ucontext.h>
#include <cstdio>
#include <cstdlib>
#include <cmath>
#include <cstring>
#include <vector>
#include <cstdint>
static const int MAXT=1024;
static ucontext_t sched, ctx[MAXT]; static char *stk[MAXT]; static int state[MAXT]; // 0 run,1 tg barrier,2 sg barrier,3 done
static int cur,nt,grp[3],ng[3],ls[3]; static uint32_t slot[MAXT];
static void (*body)();
static void wait_(int s){ state[cur]=s; swapcontext(&ctx[cur],&sched); }
extern "C" {
int o_sreg(int r){ switch(r){case 38:return cur%ls[0];case 39:return cur/ls[0]%ls[1];case 40:return cur/(ls[0]*ls[1]);case 41:return ls[0];case 42:return ls[1];case 43:return ls[2];case 44:return grp[0];case 45:return grp[1];case 46:return grp[2];case 47:return ng[0];case 48:return ng[1];case 49:return ng[2];case 12:return cur%32;} fprintf(stderr,"sreg %d\n",r); exit(1);}
void o_barrier(){ wait_(1); }
int o_shfl(int k,int v,int x){ int base=cur&~31,l=cur&31; slot[cur]=v; wait_(2); int s= k==0?x&31 : k==1?l-x : k==2?l+x : l^x; if(s<0||s>31||base+s>=nt) s=l; int r=slot[base+s]; wait_(2); return r; }
int o_vote(int op,int p){ int base=cur&~31; slot[cur]=p; wait_(2); uint32_t m=0; int all=1,any=0; for(int i=0;i<32&&base+i<nt;i++){ if(slot[base+i]){m|=1u<<i;any=1;} else all=0; } wait_(2); return op==3?(int)m: op==0?all:op==1?any:0; }
}
static void tramp(){ body(); state[cur]=3; swapcontext(&ctx[cur],&sched); }
void run(void(*f)(),int lx,int gx){
  body=f; ls[0]=lx;ls[1]=ls[2]=1; ng[0]=gx;ng[1]=ng[2]=1; nt=lx;
  for(int i=0;i<nt;i++) if(!stk[i]) stk[i]=(char*)malloc(1<<20);
  for(int g=0;g<gx;g++){ grp[0]=g; grp[1]=grp[2]=0;
    for(int i=0;i<nt;i++){ getcontext(&ctx[i]); ctx[i].uc_stack.ss_sp=stk[i]; ctx[i].uc_stack.ss_size=1<<20; ctx[i].uc_link=&sched; makecontext(&ctx[i],tramp,0); state[i]=0; }
    for(;;){ int ran=0; for(int i=0;i<nt;i++) if(state[i]==0){ cur=i; swapcontext(&sched,&ctx[i]); ran=1; }
      if(ran) continue;
      // release subgroups whose live lanes all wait at a subgroup point
      int rel=0; for(int b=0;b<nt;b+=32){ int all=1,any=0; for(int i=b;i<b+32&&i<nt;i++){ if(state[i]==2) any=1; else if(state[i]!=3) all=0; } if(all&&any) for(int i=b;i<b+32&&i<nt;i++) if(state[i]==2){state[i]=0;rel=1;} }
      if(rel) continue;
      int w=0,other=0; for(int i=0;i<nt;i++){ if(state[i]==1) w++; else if(state[i]!=3) other++; }
      if(other){ fprintf(stderr,"deadlock g=%d\n",g); exit(1);} if(!w) break; for(int i=0;i<nt;i++) if(state[i]==1) state[i]=0; }
  }
}
