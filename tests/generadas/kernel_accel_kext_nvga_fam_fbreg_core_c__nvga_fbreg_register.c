// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvga_fbreg_register (kernel/accel/kext/nvga_fam_fbreg_core.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/accel/kext/nvga_fam_fbreg_core.c"

struct M{uint32_t n; void*pipe[16]; void*drv[16]; int cf,cf_after,sf,pf,dfail,stuck,jump,nullpipe,found,cnt,mc,rs,rsadd,setn;};
static struct M m; static struct nvga_fbreg R;
static int o_count(void*c,uint32_t*n){m.cnt++; if(m.cf||(m.cf_after&&m.cnt>m.cf_after))return -1; *n=m.n; return 0;}
static int o_set(void*c,uint32_t n){ if(m.sf)return -1; if(!m.setn) m.n=n; return 0;}
static void o_found(void*c,void*fb){m.found++; if(m.stuck)return; if(!m.nullpipe){m.pipe[m.n]=(char*)fb+1000; m.drv[m.n]=fb;} else m.pipe[m.n]=0; m.n+=m.jump?2:1;}
static int o_pipe(void*c,uint32_t i,void**p){ if(m.pf)return -1; *p=m.pipe[i]; return 0;}
static int o_pfb(void*c,void*p,void**fb){ if(m.dfail)return -1; for(int i=0;i<16;i++) if(m.pipe[i]==p){*fb=m.drv[i];return 0;} return -1;}
static void o_rescan(void*c){m.rs++; m.n+=m.rsadd;}
static void o_mc(void*c){m.mc++;}
static const struct nvga_fbreg_ops O={0,o_count,o_set,o_found,o_pipe,o_pfb,o_rescan,o_mc};
static char fbs[8][2000];
static void rs(int heads){memset(&m,0,sizeof m); memset(&R,0,sizeof R); for(int i=0;i<heads;i++) assert(nvga_fbreg_publish(&R,fbs[i],i)==NVGA_FBREG_PUB_STORED);}
static uint32_t lb,la;
static uint32_t go(int hm){uint32_t b=99,a=99; uint32_t s=nvga_fbreg_register(&R,&O,hm,&b,&a); assert(s==R.last_status); m.setn=0; lb=b; la=a; return s;}
int main(void){
 rs(2); R.poisoned=1; assert(go(1)==NVGA_FBREG_POISONED && !m.found && !lb && !la && R.st.walks==1);
 rs(2); assert(go(0)==NVGA_FBREG_NO_MACHINE && !m.found);
 rs(0); assert(go(1)==NVGA_FBREG_NO_PRIMARY && !m.cnt);
 rs(2); m.cf=1; assert(go(1)==NVGA_FBREG_COUNT_UNKNOWN && !m.found && R.st.unknown==1 && !lb && !la);
 rs(2); m.n=3; assert(go(1)==NVGA_FBREG_DONE && lb==3 && la==5 && m.found==2 && R.piped==3 && R.st.piped==2 && R.slot[1].registered);
 assert(go(1)==NVGA_FBREG_DONE && lb==5 && la==5 && m.found==2);
 rs(4); assert(go(1)==NVGA_FBREG_DONE && la==4 && R.piped==15);
 rs(3); R.slot[1].fb=0; assert(go(1)==NVGA_FBREG_DONE && m.found==1);
 rs(2); m.stuck=1; assert(go(1)==NVGA_FBREG_COUNT_STUCK && m.found==1 && !R.slot[0].registered && !R.poisoned);
 rs(2); nvga_fbreg_register(&R,&O,1,0,0); assert(m.n==2);
 return 0;}
