// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvga_vram_pitch_for (kernel/accel/src/nvga_core.c), escrita por Claude */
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
int main(void){ init(); g.pitch_rows=1;
 struct nvga_plane_desc d; memset(&d,0,sizeof d); d.layout=NVGA_LAYOUT_PITCH; d.height=10; d.bytes_per_row=192; d.bytes=1920;
 assert(nvga_vram_pitch_for(&g,&d)==256);
 d.bytes=1919; assert(!nvga_vram_pitch_for(&g,&d)); d.bytes=1920;
 g.pitch_rows=0; assert(!nvga_vram_pitch_for(&g,&d)); g.pitch_rows=1;
 assert(!nvga_vram_pitch_for(&g,0));
 d.layout=NVGA_LAYOUT_BLOCK_LINEAR; assert(!nvga_vram_pitch_for(&g,&d)); d.layout=NVGA_LAYOUT_PITCH;
 d.height=0; assert(!nvga_vram_pitch_for(&g,&d)); d.height=1;
 d.bytes_per_row=256; assert(!nvga_vram_pitch_for(&g,&d));
 d.bytes_per_row=1; assert(nvga_vram_pitch_for(&g,&d)==128);
 d.bytes_per_row=129; assert(nvga_vram_pitch_for(&g,&d)==256);
 d.bytes_per_row=0xffffff81u; d.bytes=~0ull; assert(!nvga_vram_pitch_for(&g,&d));
 d.bytes_per_row=0xffffff01u; assert(nvga_vram_pitch_for(&g,&d)==0xffffff80u);
 return 0;}
