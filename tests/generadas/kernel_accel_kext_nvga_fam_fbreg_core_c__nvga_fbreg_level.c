// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvga_fbreg_level (kernel/accel/kext/nvga_fam_fbreg_core.c), escrita por Claude */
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
static struct nvga_fbreg_result L(int l,int hm){return nvga_fbreg_level(&R,&O,l,hm);}
int main(void){ struct nvga_fbreg_result r;
 rs(1); r=L(0,1); assert(r.ior==NVGA_IOR_BAD_ARGUMENT && R.st.bad_levels==1 && R.st.levels==1 && !m.found);
 r=L(5,1); assert(r.ior==NVGA_IOR_BAD_ARGUMENT && !m.found);
 r=L(1,0); assert(r.ior==NVGA_IOR_SUCCESS && r.status==NVGA_FBREG_NO_MACHINE && R.last_status==r.status && !m.found && R.last_level==1);
 R.poisoned=1; r=L(1,1); assert(r.status==NVGA_FBREG_POISONED && !m.found);
 rs(1); r=L(1,1); assert(r.status==0 && r.did==(NVGA_FBREG_DID_REGISTER|NVGA_FBREG_DID_ARM) && r.before==0 && r.after==1 && m.mc==1 && R.armed==1 && R.st.arms==1);
 r=L(1,1); assert(r.did==NVGA_FBREG_DID_REGISTER && m.mc==1);
 r=L(3,1); assert(r.did==(NVGA_FBREG_DID_REGISTER|NVGA_FBREG_DID_REDELIVER) && m.mc==2 && R.st.redeliveries==1);
 r=L(4,1); assert(m.mc==3 && R.last_level==4);
 R.armed=0; r=L(2,1); assert(r.did==0 && !m.rs && r.before==1 && r.after==1 && m.mc==3);
 r=L(3,1); assert(r.did==(NVGA_FBREG_DID_REGISTER|NVGA_FBREG_DID_ARM) && m.mc==4);
 R.piped=0; r=L(3,1); assert(m.mc==4); R.armed=0; r=L(3,1); assert(m.mc==4);
 rs(1); m.rsadd=1; R.piped=1; m.pipe[0]=fbs[5]; m.drv[0]=fbs[0]; r=L(2,1); assert(m.rs==1 && R.st.rescans==1 && r.before==0 && r.after==1 && r.did==(NVGA_FBREG_DID_RESCAN|NVGA_FBREG_DID_ARM) && m.mc==1);
 rs(1); r=L(2,1); assert(r.did==NVGA_FBREG_DID_RESCAN && !m.mc && r.status==0);
 rs(1); m.cf=1; r=L(2,1); assert(r.status==NVGA_FBREG_COUNT_UNKNOWN && R.st.unknown==1 && !m.rs && R.last_status==r.status);
 rs(1); m.cf_after=1; r=L(2,1); assert(r.status==NVGA_FBREG_COUNT_UNKNOWN && m.rs==1 && R.st.unknown==1 && R.last_status==r.status);
 rs(1); m.stuck=1; r=L(1,1); assert(r.status==NVGA_FBREG_COUNT_STUCK && !m.mc);
 /* verificacion falla */
 rs(1); m.cf_after=2; r=L(1,1); assert(r.status==NVGA_FBREG_COUNT_UNKNOWN && R.last_status==r.status && !m.mc && !R.armed);
 return 0;}
