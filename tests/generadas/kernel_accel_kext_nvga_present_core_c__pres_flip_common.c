// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de pres_flip_common (kernel/accel/kext/nvga_present_core.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/accel/kext/nvga_present_core.c"

static struct nvga_pres p;
static int hi_fail,fg_busy,fl_ret,mr_fail,ad_fail,ka_fail,nkick,nsfree,nkfree,nunref,nvalloc,nlog,nflip;
static void *lastss,*freedss,*freedkm; static uint64_t li,lv,llog; static uint32_t lf,lhead,hch=1,hmm=2,hnd=55;
static struct nvga_pres_head H={0,64,32,0,1ull<<5};
static int o_hi(void*c,struct nvga_pres_head*o){ if(hi_fail) return 1; *o=H; return 0; }
static void *o_ka(void*c,uint64_t b){ return ka_fail?0:(void*)0x1000; }
static void o_kf(void*c,void*k){ nkfree++; freedkm=k; }
static int o_mr(void*c,void*k,uint32_t*a,uint32_t*b){ *a=hch; *b=hmm; return mr_fail; }
static uint32_t o_ad(void*c,uint32_t a,uint32_t b,uint64_t n,uint32_t*h){ *h=hnd; return ad_fail; }
static int o_fg(void*c,void*k){ return fg_busy; }
static int o_fl(void*c,uint32_t head,void*k,uint32_t w,uint32_t h,uint32_t pi,uint32_t f,void*ss,uint64_t i,uint64_t v){
 nflip++; lhead=head; lastss=ss; li=i; lv=v; lf=f; assert(w==64&&h==32&&pi==256); return fl_ret; }
static void o_sf(void*c,void*s){ nsfree++; freedss=s; }
static void o_kick(void*c){ nkick++; }
static void r_log(){ nlog++; }
static uint32_t r_va(void*c,uint64_t b,uint32_t l,uint32_t*m,uint64_t*g){ nvalloc++; *m=9; *g=b; return 77; }
static void r_un(void*c,uint32_t r){ nunref++; }
static struct nvga_plane_desc D;
static void init(void){
 memset(&p,0,sizeof p);
 p.ops.head_info=o_hi; p.ops.kalloc=o_ka; p.ops.kfree=o_kf; p.ops.memory_rm=o_mr; p.ops.adopt=o_ad; p.ops.forget=o_fg;
 p.ops.flip=o_fl; p.ops.sem_free=o_sf; p.ops.kick=o_kick;
 p.rm.vram_alloc=r_va; p.rm.sem_unref=r_un; p.rm.log=(void*)r_log; p.enabled=1;
 D.width=64; D.height=32; D.bytes_per_row=256; D.format=NVGA_FOURCC_BGRA; D.bytes=8192; D.layout=NVGA_LAYOUT_PITCH;
}
static uint32_t F(uint32_t head,void*ss){ return pres_flip_common(&p,head,5,&D,ss,3,4); }
int main(void){ init();
 assert(F(0,0)==NVGA_ST_UNSUPPORTED&&p.stats.flip_not_scanout==1&&!nflip);
 p.scans[0].state=NVGA_PRES_LIVE; p.scans[0].rm_memory=5;
 assert(F(0,0)==NVGA_ST_UNSUPPORTED&&p.stats.flip_not_scanout==2);
 p.scans[0].kmem=(void*)8; p.enabled=0; assert(F(0,0)==NVGA_ST_UNSUPPORTED&&p.stats.flip_not_scanout==3); p.enabled=1;
 assert(F(0,0)==NVGA_ST_OK&&nflip==1&&lf==5&&li==3&&lv==4&&!lastss&&p.stats.flips==1&&!p.stats.flip_waits);
 assert(F(0,(void*)9)==NVGA_ST_OK&&lastss==(void*)9&&p.stats.flips==1&&p.stats.flip_waits==1);
 assert(F(1,0)==NVGA_ST_UNSUPPORTED&&p.stats.flip_wrong_size==1&&p.stats.last_head==1);
 H.head=1; assert(F(1,0)==NVGA_ST_OK&&lhead==1); H.head=0;
 hi_fail=1; assert(F(0,0)==NVGA_ST_UNSUPPORTED&&p.stats.flip_wrong_size==2); hi_fail=0;
 D.width=65; assert(F(0,0)==NVGA_ST_UNSUPPORTED); D.width=64;
 fl_ret=-2; assert(F(0,0)==NVGA_ST_RM&&p.stats.flip_refused==1&&p.stats.last_flip_status==(uint32_t)-2&&p.stats.flips==2);
 return 0;}
