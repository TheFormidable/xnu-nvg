// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvga_export (kernel/accel/src/nvga_core.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/accel/src/nvga_core.c"

#include <assert.h>
static int Na,Nf,Ns,Nc,Ncr,Nun,Nref,Nfl,Nfw,Narm,Ndis,Nlog,Nex,Ncl,Nread;
static uint32_t Ra,Rs,Rc,Rex,Rref,Rread,Rfl,Rfw,Rffd,Rarm; static int Rcl=1,Rfd=1;
static uint64_t T=1000000,SEM,GOTX,LA,LB,Cbytes,Cck; static int Cto,Sg; static uint32_t Sc,Sm,Cmem,Unv,Freed,Csp,Cvp,Crw,Crows,Fsem,Fmem,Fhead,Disv; static const char *LW="";
static uint32_t m_alloc(void*c,uint64_t b,uint32_t l,uint32_t*h,uint64_t*g){Na++; if(Ra)return Ra; *h=100+Na; *g=b+GOTX; return 0;}
static void m_free(void*c,uint32_t h){Nf++;Freed=h;}
static uint32_t m_share(void*c,uint32_t m,uint32_t cl,int g){Ns++;Sm=m;Sc=cl;Sg=g;return Rs;}
static int m_cot(void*c,uint32_t cl,uint64_t t){Ncl++;return Rcl;}
static int m_fot(void*c,int32_t f,uint64_t t){return Rfd;}
static uint32_t m_exp(void*c,uint32_t m,int32_t f){Nex++;return Rex;}
static uint32_t m_copy(void*c,uint32_t m,uint64_t ck,uint64_t b,int to){Nc++;Cmem=m;Cck=ck;Cbytes=b;Cto=to;return Rc;}
static uint32_t m_rows(void*c,uint32_t m,uint64_t ck,uint32_t sp,uint32_t vp,uint32_t rb,uint32_t rows,int to){Ncr++;Cmem=m;Cck=ck;Csp=sp;Cvp=vp;Crw=rb;Crows=rows;Cto=to;return Rc;}
static uint32_t m_ref(void*c,uint32_t cl,uint32_t o,uint32_t i,uint32_t*s){Nref++; if(Rref)return Rref; *s=500+Nref; return 0;}
static uint32_t m_reffd(void*c,int32_t f,uint32_t i,uint32_t*s){if(Rffd)return Rffd; *s=700; return 0;}
static uint32_t m_read(void*c,uint32_t s,uint64_t*v){Nread++;*v=SEM;return Rread;}
static void m_unref(void*c,uint32_t s){Nun++;Unv=s;}
static uint32_t m_flip(void*c,uint32_t h,uint32_t m,const struct nvga_plane_desc*d){Nfl++;Fhead=h;Fmem=m;return Rfl;}
static uint32_t m_fw(void*c,uint32_t h,uint32_t m,const struct nvga_plane_desc*d,uint32_t s,uint64_t v){Nfw++;Fsem=s;return Rfw;}
static uint64_t m_now(void*c){return T;}
static void m_log(void*c,const char*w,uint32_t s,uint32_t p,uint64_t a,uint64_t b){Nlog++;LW=w;LA=a;LB=b;}
static uint32_t m_arm(void*c,uint32_t s,uint64_t v){Narm++;return Rarm;}
static void m_dis(void*c,uint32_t s,uint64_t v){Ndis++;Disv=s;}
static struct nvga_backend BE={.client=9,.vram_alloc=m_alloc,.vram_free=m_free,.share=m_share,.client_of_task=m_cot,.fd_of_task=m_fot,.export_fd=m_exp,.copy=m_copy,.sem_ref=m_ref,.sem_read=m_read,.sem_unref=m_unref,.sem_ref_fd=m_reffd,.flip=m_flip,.now_ns=m_now,.log=m_log,.sem_arm=m_arm,.sem_disarm=m_dis,.copy_rows=m_rows};
static struct nvga G; static struct nvga_plane PL[4];
static struct nvga_plane_desc D0={.width=64,.height=16,.bytes_per_row=256,.format=1,.bytes=4096,.layout=1};
__attribute__((unused)) static void setup(void){nvga_init(&G,&BE,PL,4,1<<30);}
__attribute__((unused)) static struct nvga_plane*add(uint32_t s){assert(nvga_plane_add(&G,s,0,1,&D0,s+1000)==0);for(int i=0;i<4;i++)if(PL[i].surface==s)return &PL[i];return 0;}
__attribute__((unused)) static struct nvga_plane*vr(uint32_t s){struct nvga_plane*p=add(s);assert(nvga_plane_vram(&G,s,0)==0);return p;}
__attribute__((unused)) static uint32_t grant(uint64_t t,uint32_t s,uint32_t cl){struct nvga_surf_share r={.version=2,.surface=s,.client=cl,.size=4096};nvga_grant(&G,t,1,&r);return r.status;}
__attribute__((unused)) static struct nvga_hold*mkhold(struct nvga_plane*p,int k,int armed){struct nvga_hold*h=&p->holds[k];h->id=k+1;h->task=1;h->armed=armed;h->sem_ref=50+k;h->value=10;h->t_open=T;h->t_arm=T;return h;}
static struct nvga_surf_export R(uint32_t s,int fd,uint64_t sz){struct nvga_surf_export r={.surface=s,.fd=fd,.size=sz,.block=3,.pad=4};return r;}
#define E(h,st) do{nvga_export(&G,5,h,&r);assert(r.status==(st));}while(0)
int main(void){
 setup(); struct nvga_plane*p=add(1); struct nvga_surf_export r;
 r=R(0,1,4096); E(1,NVGA_ST_INVALID); assert(r.block==0&&r.pad==0&&G.stats.export_refused==1);
 r=R(1,-1,4096); E(1,NVGA_ST_INVALID); r=R(1,1,0); E(1,NVGA_ST_INVALID);
 r=R(1,1,4096); E(0,NVGA_ST_NO_SURFACE); r=R(2,1,4096); E(1,NVGA_ST_NO_SURFACE);
 Rfd=0; r=R(1,1,4096); E(1,NVGA_ST_NOT_OWNER); Rfd=1;
 r=R(1,1,100000); E(1,NVGA_ST_INVALID); assert(!p->rm_memory);
 Ra=1; r=R(1,1,4096); E(1,NVGA_ST_NO_VRAM); Ra=0;
 Rex=1; r=R(1,1,4096); E(1,NVGA_ST_RM); assert(!p->grants[0].task&&G.stats.export_refused==9&&G.stats.exports==0); Rex=0;
 p->grants[1]=(struct nvga_grant){.client=3,.task=2};
 r=R(1,0,4096); E(1,0); assert(r.size==4096&&r.block==p->block&&r.block&&G.stats.exports==1);
 assert(p->grants[0].client==0&&p->grants[0].fd==0&&p->grants[0].task==5);
 r=R(1,8,4096); E(1,0); assert(p->grants[2].fd==8&&p->grants[1].client==3);
 for(int k=0;k<16;k++)p->grants[k]=(struct nvga_grant){.client=100+k,.task=7};
 Nex=0; r=R(1,1,4096); E(1,NVGA_ST_LIMIT); assert(Nex==0&&p->holds[0].id==0);
 p->grants[15].task=0; r=R(1,9,4096); E(1,0); assert(p->grants[15].fd==9);
}
