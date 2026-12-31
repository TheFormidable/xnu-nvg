// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de ensure_vram (kernel/accel/src/nvga_core.c), escrita por Claude */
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
static struct nvga_plane *p;
static void mk(void){ init(); p=&pl[0]; p->surface=1; p->valid=NVGA_VALID_SYS; p->desc.bytes=1000; p->desc.layout=NVGA_LAYOUT_PITCH; }
static void victim(uint64_t n){ pl[1].surface=2; pl[1].rm_memory=9; pl[1].vram_bytes=n; pl[1].valid=NVGA_VALID_SYS|NVGA_VALID_VRAM; g.vram_used=n; }
int main(void){
 mk(); assert(ensure_vram(&g,p)==NVGA_ST_OK&&p->rm_memory==33&&p->vram_bytes==1000&&g.vram_used==1000&&p->block==1&&g.stats.pageon==1&&ncopy==1&&cdir==1&&(p->valid&NVGA_VALID_VRAM)&&!nlog&&!g.diag_pageon_granted);
 assert(ensure_vram(&g,p)==0&&nalloc==1&&ncopy==1);
 mk(); p->cpu_write=1; assert(ensure_vram(&g,p)==NVGA_ST_BUSY&&!nalloc);
 mk(); p->holds[0].id=1; assert(ensure_vram(&g,p)==NVGA_ST_BUSY);
 mk(); p->holds[0].id=1; p->valid|=NVGA_VALID_VRAM; p->rm_memory=4; assert(ensure_vram(&g,p)==0&&!ncopy&&!nalloc);
 mk(); p->valid=0; assert(ensure_vram(&g,p)==NVGA_ST_INVALID&&!nalloc);
 mk(); p->valid=0; p->rm_memory=4; assert(ensure_vram(&g,p)==NVGA_ST_INVALID&&!ncopy);
 mk(); p->desc.layout=NVGA_LAYOUT_BLOCK_LINEAR; assert(ensure_vram(&g,p)==NVGA_ST_UNSUPPORTED&&!nalloc);
 mk(); p->desc.vram_min=5000; be.vram_alloc_plane=b_pla; p->writes=3; p->unwritten_flips=2; assert(ensure_vram(&g,p)==0&&a_bytes==5000&&nplalloc==1&&!p->writes&&!p->unwritten_flips);
 mk(); p->desc.vram_min=500; assert(ensure_vram(&g,p)==0&&a_bytes==1000);
 mk(); g.vram_budget=1000; assert(ensure_vram(&g,p)==0);
 mk(); g.vram_budget=999; assert(ensure_vram(&g,p)==NVGA_ST_NO_VRAM&&!nalloc&&!nlog);
 mk(); g.vram_budget=1000; victim(1001); assert(ensure_vram(&g,p)==NVGA_ST_NO_VRAM&&!nfree&&!nlog);
 mk(); g.vram_budget=1500; victim(800); assert(ensure_vram(&g,p)==0&&nfree==1&&g.stats.evictions==1&&g.vram_used==1000);
 mk(); g.vram_budget=1500; victim(500); assert(ensure_vram(&g,p)==0&&!nfree);
 mk(); g.vram_budget=1500; victim(800); pl[1].kernel_pins=1; assert(ensure_vram(&g,p)==NVGA_ST_NO_VRAM&&!nalloc&&nlog==1&&la==800&&lb==1500);
 mk(); victim(100); fail_n=1; be.vram_alloc_plane=b_pla; assert(ensure_vram(&g,p)==0&&nplalloc==2&&g.stats.evict_retries==1&&nfree==1);
 mk(); victim(100); fail_n=1; assert(ensure_vram(&g,p)==0&&nalloc==2&&!nplalloc);
 mk(); fail_n=1; assert(ensure_vram(&g,p)==NVGA_ST_NO_VRAM&&nalloc==1&&!nfree&&nlog==1&&lb==7&&la==1000&&!p->rm_memory);
 mk(); ret_h=0; assert(ensure_vram(&g,p)==NVGA_ST_NO_VRAM&&!nfree&&!p->rm_memory);
 mk(); got_add=(uint64_t)-1; assert(ensure_vram(&g,p)==NVGA_ST_NO_VRAM&&nfree==1&&freed_h==33);
 mk(); g.vram_budget=1000; got_add=1; assert(ensure_vram(&g,p)==NVGA_ST_NO_VRAM&&nfree==1&&!g.vram_used);
 mk(); g.next_block=0xffffffffu; assert(ensure_vram(&g,p)==0&&p->block==1);
 mk(); copy_rc=1; assert(ensure_vram(&g,p)==NVGA_ST_RM&&!(p->valid&NVGA_VALID_VRAM)&&!g.stats.pageon);
 mk(); p->grants[0].task=1; p->grants[NVGA_MAX_GRANTS-1].task=2; p->scanout=3; p->rm_memory=4;
 for(int i=1;i<=512;i++){ p->valid=NVGA_VALID_SYS; int b=nlog; assert(ensure_vram(&g,p)==0); int want=!(i&(i-1))||!(i&255); assert(nlog-b==want); if(want) assert(la==(2|3<<8)&&lb==(uint64_t)i); }
 assert(g.diag_pageon_granted==512);
 return 0;}
