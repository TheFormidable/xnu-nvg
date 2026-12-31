// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvga_rmc_open (kernel/accel/kext/nvga_fam_rmc.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/accel/kext/nvga_fam_rmc.c"

static int lk, wakes, found=1, ret, give=1, att=1, sta=1, puts_, rels, dets, atts, stas;
static int rmv, ucv, car;
static void L(void*c){assert(!lk);lk=1;} static void U(void*c){assert(lk);lk=0;} static void Wk(void*c){wakes++;}
static void *F(void*c){assert(!lk);return found?&rmv:0;} static void P(void*c,void*r){assert(r==&rmv);puts_++;}
static int task, sec; static uint32_t kd;
static uint32_t N(void*c,void*r,void*t,void*se,uint32_t k,void**uc){assert(r==&rmv&&t==&task&&se==&sec);kd=k; if(give)*uc=&ucv; return ret;}
static int A(void*c,void*u,void*cr){assert(u==&ucv&&cr==&car);atts++;return att;}
static int S(void*c,void*u,void*cr){assert(u==&ucv&&cr==&car);stas++;return sta;}
static void D(void*c,void*u,void*cr){assert(u==&ucv&&cr==&car);dets++;}
static void Re(void*c,void*u){assert(u==&ucv);rels++;}
static struct nvga_rmc s; static struct nvga_rmc_ops o={0,L,U,Wk,F,P,N,A,S,D,Re};
static void *h;
static uint32_t go(void){ found=found; h=&s; puts_=rels=dets=atts=stas=0; uint32_t r=nvga_rmc_open(&s,&o,&task,&sec,NVGA_RMC_RMT_FIRST+3,&h); assert(!lk && s.inflight==0); return r; }
static void reset(void){ nvga_rmc_init(&s); nvga_rmc_add_carrier(&s,&car); found=1;ret=NVGA_IOR_SUCCESS;give=1;att=1;sta=1; }
int main(void){
 reset(); assert(go()==NVGA_IOR_SUCCESS && h==&ucv && kd==3 && puts_==1 && !rels && !dets && s.st.opened==1 && s.st.opens==1 && atts==1&&stas==1);
 h=&s; assert(nvga_rmc_open(&s,&o,&task,&sec,0,&h)==NVGA_IOR_BAD_ARGUMENT && !h && !lk);
 assert(nvga_rmc_open(&s,&o,0,&sec,NVGA_RMC_RMT_FIRST,&h)==NVGA_IOR_BAD_ARGUMENT);
 assert(nvga_rmc_open(&s,&o,&task,&sec,NVGA_RMC_RMT_FIRST,0)==NVGA_IOR_BAD_ARGUMENT);
 assert(s.st.refused_args==3 && s.st.opens==4 && s.inflight==0 && !lk);
 reset(); s.closing=1; assert(go()==NVGA_IOR_NOT_ATTACHED && !h && s.st.refused_closing==1);
 reset(); found=0; assert(go()==NVGA_IOR_NOT_ATTACHED && !h && s.st.no_rm==1 && !puts_);
 reset(); ret=0x123; assert(go()==0x123 && s.st.rm_refused==1 && s.st.last_rm_status==0x123 && rels==1 && puts_==1 && !h);
 reset(); ret=0x123; give=0; assert(go()==0x123 && rels==0);
 reset(); give=0; assert(go()==NVGA_IOR_NO_RESOURCES && s.st.rm_empty==1 && !rels);
 reset(); s.count=0; assert(go()==NVGA_IOR_NO_RESOURCES && s.st.no_carrier==1 && rels==1 && !atts);
 reset(); att=0; assert(go()==NVGA_IOR_INTERNAL_ERROR && s.st.attach_failed==1 && rels==1 && !stas && !dets && !h);
 reset(); sta=0; assert(go()==NVGA_IOR_INTERNAL_ERROR && s.st.start_failed==1 && rels==1 && dets==1 && !h);
 return 0;}
