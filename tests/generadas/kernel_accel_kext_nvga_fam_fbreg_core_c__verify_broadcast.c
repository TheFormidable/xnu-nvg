// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de verify_broadcast (kernel/accel/kext/nvga_fam_fbreg_core.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/accel/kext/nvga_fam_fbreg_core.c"

static uint32_t cnt,inc=1,setv,nset; static int cfail_at=-1,ncount,pa_fail,pf_fail,set_fail,set_noop; static void *pipes[8],*drv[8]; static int fbs[4];
static int o_c(void*c,uint32_t*n){ if(ncount++==cfail_at) return -1; *n=cnt; return 0; }
static int o_sc(void*c,uint32_t n){ nset++; setv=n; if(set_fail) return -1; if(!set_noop) cnt=n; return 0; }
static void o_fd(void*c,void*f){ cnt+=inc; }
static int o_pa(void*c,uint32_t i,void**p){ if(pa_fail) return -1; *p=pipes[i]; return 0; }
static int o_pf(void*c,void*p,void**f){ if(pf_fail) return -1; *f=*(void**)p; return 0; }
static struct nvga_fbreg r; static struct nvga_fbreg_ops o={0,o_c,o_sc,o_fd,o_pa,o_pf,0,0};
static uint32_t V(uint32_t e){ ncount=0; return verify_broadcast(&r,&o,e); }
static void init(void){ memset(&r,0,sizeof r); cfail_at=-1; pa_fail=pf_fail=0; cnt=2; for(int i=0;i<2;i++){ r.slot[i].fb=&fbs[i]; drv[i]=&fbs[i]; pipes[i]=&drv[i]; } r.piped=3; }
int main(void){
 init(); assert(V(2)==NVGA_FBREG_DONE);
 init(); cfail_at=0; assert(V(2)==NVGA_FBREG_COUNT_UNKNOWN);
 init(); assert(V(3)==NVGA_FBREG_COUNT_JUMP);
 init(); cnt=0; assert(V(0)==NVGA_FBREG_COUNT_JUMP);
 init(); pa_fail=1; assert(V(2)==NVGA_FBREG_PIPE_UNKNOWN);
 init(); pipes[1]=0; assert(V(2)==NVGA_FBREG_PIPE_NULL);
 init(); pf_fail=1; assert(V(2)==NVGA_FBREG_PIPE_FB_UNKNOWN);
 init(); drv[1]=0; assert(V(2)==NVGA_FBREG_PIPE_OTHER_FB);
 init(); r.piped=1; drv[1]=&fbs[3]; assert(V(2)==NVGA_FBREG_DONE);
 init(); drv[1]=&fbs[0]; r.piped=1; assert(V(2)==NVGA_FBREG_PIPE_OTHER_FB);
 init(); cnt=1; r.piped=3; assert(V(1)==NVGA_FBREG_PIPE_OTHER_FB);
 init(); r.piped=0; drv[0]=drv[1]=&fbs[3]; assert(V(2)==NVGA_FBREG_PIPE_OTHER_FB);
 init(); r.piped=2; drv[0]=&fbs[3]; assert(V(2)==NVGA_FBREG_PIPE_OTHER_FB);
 return 0;}
