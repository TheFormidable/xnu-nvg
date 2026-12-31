// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvga_fbreg_publish (kernel/accel/kext/nvga_fam_fbreg_core.c), escrita por Claude */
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
int main(void){ rs(0); R.slot[0].registered=1;
 assert(nvga_fbreg_publish(&R,0,0)==NVGA_FBREG_PUB_NULL && !R.published);
 assert(nvga_fbreg_publish(&R,fbs[0],4)==NVGA_FBREG_PUB_OUT_OF_RANGE && R.st.out_of_range==1 && !R.published);
 assert(nvga_fbreg_publish(&R,fbs[0],1ull<<32)==NVGA_FBREG_PUB_OUT_OF_RANGE);
 assert(nvga_fbreg_publish(&R,fbs[0],0)==NVGA_FBREG_PUB_STORED && R.slot[0].fb==fbs[0] && !R.slot[0].registered && R.published==1 && R.st.published==1);
 assert(nvga_fbreg_publish(&R,fbs[0],0)==NVGA_FBREG_PUB_AGAIN && R.st.again==1);
 assert(nvga_fbreg_publish(&R,fbs[1],0)==NVGA_FBREG_PUB_DUPLICATE && R.st.duplicates==1 && R.slot[0].fb==fbs[0]);
 assert(nvga_fbreg_publish(&R,fbs[3],3)==NVGA_FBREG_PUB_STORED && R.published==9 && R.st.published==2); return 0;}
