// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de register_head (kernel/accel/kext/nvga_fam_fbreg_core.c), escrita por Claude */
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
static uint32_t n;
static uint32_t run(void){ ncount=0; return register_head(&r,&o,1,&n); }
static void init(void){ memset(&r,0,sizeof r); r.slot[1].fb=&fbs[1]; cnt=n=2; inc=1; nset=0; cfail_at=-1; pa_fail=pf_fail=set_fail=set_noop=0; drv[2]=&fbs[1]; pipes[2]=&drv[2]; }
int main(void){
 init(); assert(run()==NVGA_FBREG_DONE&&n==3&&r.piped==2&&r.slot[1].registered&&r.st.piped==1&&r.st.registered==1&&r.st.found_calls==1&&!r.poisoned);
 init(); cfail_at=0; assert(run()==NVGA_FBREG_COUNT_UNKNOWN&&n==2&&r.poisoned==1&&r.slot[1].registered==1&&r.st.unknown==1);
 init(); inc=0; assert(run()==NVGA_FBREG_COUNT_STUCK&&n==2&&!r.slot[1].registered&&r.st.stuck==1&&!r.poisoned);
 init(); inc=2; assert(run()==NVGA_FBREG_COUNT_JUMP&&n==4&&r.poisoned==1&&r.slot[1].registered==1&&r.st.jumps==1);
 init(); pa_fail=1; assert(run()==NVGA_FBREG_PIPE_UNKNOWN&&r.poisoned==1&&r.slot[1].registered==1&&r.st.unknown==1);
 init(); pipes[2]=0; assert(run()==NVGA_FBREG_PIPE_NULL&&n==2&&cnt==2&&setv==2&&r.st.rollbacks==1&&!r.slot[1].registered&&!r.poisoned&&r.st.pipe_null==1);
 init(); pipes[2]=0; set_fail=1; assert(run()==NVGA_FBREG_ROLLBACK_REFUSED&&n==3&&r.poisoned==1&&r.slot[1].registered==1&&r.st.rollback_refused==1);
 init(); pipes[2]=0; set_noop=1; assert(run()==NVGA_FBREG_ROLLBACK_REFUSED&&n==3);
 init(); pipes[2]=0; cfail_at=1; assert(run()==NVGA_FBREG_ROLLBACK_REFUSED&&n==2&&cnt==2&&r.poisoned);
 init(); pipes[2]=0; set_fail=1; cfail_at=1; cnt=2; assert(run()==NVGA_FBREG_ROLLBACK_REFUSED&&n==3);
 init(); pf_fail=1; assert(run()==NVGA_FBREG_PIPE_FB_UNKNOWN&&r.slot[1].registered&&!r.piped&&r.st.unknown==1&&!r.poisoned);
 init(); drv[2]=&fbs[0]; assert(run()==NVGA_FBREG_PIPE_OTHER_FB&&!r.piped&&r.st.other_fb==1);
 return 0;}
