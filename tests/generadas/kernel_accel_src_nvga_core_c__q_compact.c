// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de q_compact (kernel/accel/src/nvga_core.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/accel/src/nvga_core.c"


static struct nvga g; static struct nvga_backend be; static struct nvga_plane pl[4];
static int nunref,ndis,narm,arm_rc,ncopy,nrows,copy_rc,nfree,nalloc,nplalloc,nlog,fail_n,sem_rc; static uint32_t unref_v,dis_ref,arm_ref,freed_h,ret_st,ret_h; static uint64_t dis_v,arm_v,a_bytes,tnow,semv,got_add,la,lb,cbytes; static uint32_t ls,lp; static const char*lw; static int cdir;
static uint32_t rows_a[5];
static void b_unref(void*c,uint32_t r){ nunref++; unref_v=r; }
static void b_dis(void*c,uint32_t r,uint64_t v){ ndis++; dis_ref=r; dis_v=v; }
static uint32_t b_arm(void*c,uint32_t r,uint64_t v){ narm++; arm_ref=r; arm_v=v; return arm_rc; }
static uint32_t b_copy(void*c,uint32_t m,uint64_t s,uint64_t b,int d){ ncopy++; cbytes=b; cdir=d; return copy_rc; }
static uint32_t b_rows(void*c,uint32_t m,uint64_t s,uint32_t sp,uint32_t vp,uint32_t rb,uint32_t rows,int d){ nrows++; rows_a[0]=m; rows_a[1]=sp; rows_a[2]=vp; rows_a[3]=rb; rows_a[4]=rows; cdir=d; return copy_rc+5; }
static void b_free(void*c,uint32_t h){ nfree++; freed_h=h; }
static uint32_t b_alloc(void*c,uint64_t b,uint32_t l,uint32_t*h,uint64_t*got){ nalloc++; a_bytes=b; if(fail_n){ fail_n--; return ret_st; } *h=ret_h; *got=b+got_add; return 0; }
static uint32_t b_pla(void*c,const struct nvga_plane_desc*d,uint64_t b,uint32_t l,uint32_t*h,uint64_t*got){ nplalloc++; return b_alloc(c,b,l,h,got); }
static uint64_t b_now(void*c){ return tnow; }
static uint32_t b_read(void*c,uint32_t r,uint64_t*v){ *v=semv; return sem_rc; }
static void b_log(void*c,const char*w,uint32_t s,uint32_t p,uint64_t a,uint64_t b){ nlog++; lw=w; ls=s; lp=p; la=a; lb=b; }
static void init(void){ memset(&g,0,sizeof g); memset(&be,0,sizeof be); memset(pl,0,sizeof pl);
 be.sem_unref=b_unref; be.sem_disarm=b_dis; be.sem_arm=b_arm; be.copy=b_copy; be.copy_rows=b_rows; be.vram_free=b_free; be.vram_alloc=b_alloc; be.now_ns=b_now; be.sem_read=b_read; be.log=b_log;
 g.be=&be; g.planes=pl; g.nplanes=4; g.vram_budget=1<<30;
 nunref=ndis=narm=arm_rc=ncopy=nrows=copy_rc=nfree=nalloc=nplalloc=nlog=fail_n=sem_rc=0; tnow=semv=got_add=0; ret_st=7; ret_h=33; }
int main(void){ struct nvga_head h; memset(&h,0,sizeof h);
 h.q[1].state=1; h.q[1].surface=11; h.q[3].state=2; h.q[3].surface=33; h.q[2].surface=22;
 q_compact(&h); assert(h.q[0].surface==11&&h.q[0].state==1&&h.q[1].surface==33&&h.q[1].state==2);
 assert(!h.q[2].state&&!h.q[2].surface&&!h.q[3].state&&!h.q[3].surface);
 for(int i=0;i<NVGA_PRESENT_Q;i++){h.q[i].state=1;h.q[i].surface=i+1;} q_compact(&h);
 for(int i=0;i<NVGA_PRESENT_Q;i++) assert(h.q[i].surface==(uint32_t)i+1&&h.q[i].state==1);
 memset(&h,0,sizeof h); h.on_screen.state=1; h.on_screen.surface=99; h.q[0].state=1; h.q[0].surface=1; q_compact(&h); assert(h.q[0].surface==1&&!h.q[1].state&&!h.q[1].surface);
 return 0;}
