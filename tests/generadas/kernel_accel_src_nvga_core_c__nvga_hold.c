// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvga_hold (kernel/accel/src/nvga_core.c), escrita por Claude */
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
static struct nvga_plane*p; static struct nvga_hold_req r;
static uint32_t H_(uint64_t t,uint32_t op){r.op=op;r.surface=1;r.plane=0;r.status=77;nvga_hold(&G,t,33,&r);return r.status;}
static void open_(void){p->holds[0].id=0; assert(!H_(1,NVGA_HOLD_OPEN));}
int main(void){
 setup(); assert(H_(1,1)==NVGA_ST_NO_SURFACE); p=add(1); assert(H_(1,1)==NVGA_ST_NOT_OWNER);
 p->grants[0]=(struct nvga_grant){.client=4,.task=1}; p->grants[1]=(struct nvga_grant){.client=5,.task=2};
 p->cpu_locks=1; assert(H_(1,1)==NVGA_ST_BUSY); p->cpu_locks=0; p->kernel_pins=1; assert(H_(1,1)==NVGA_ST_BUSY); p->kernel_pins=0;
 T=444; assert(!H_(1,1)); assert(r.hold&&p->holds[0].id==r.hold&&p->holds[0].writer==33&&p->holds[0].task==1&&p->holds[0].t_open==444&&p->writes==1&&p->gen==1&&p->first_writer==1);
 uint32_t id=r.hold; assert(H_(2,1)==NVGA_ST_BUSY); assert(!H_(1,1)&&r.hold!=id&&p->holds[1].id==r.hold); p->holds[1].id=0;
 r.hold=id+100; assert(H_(1,2)==NVGA_ST_INVALID);
 r.hold=id; r.sem_client=0; r.sem_object=2; assert(H_(1,2)==NVGA_ST_INVALID); r.sem_client=3; r.sem_object=0; assert(H_(1,2)==NVGA_ST_INVALID);
 r.sem_object=2; Rcl=0; assert(H_(1,2)==NVGA_ST_NOT_OWNER); Rcl=1; Rref=1; assert(H_(1,2)==NVGA_ST_RM&&!p->holds[0].armed); Rref=0;
 r.value=10; T=555; assert(!H_(1,2)&&p->holds[0].armed==1&&p->holds[0].value==10&&p->holds[0].t_arm==555&&p->holds[0].sem_ref>500&&Narm==1&&p->holds[0].waiting);
 assert(H_(1,2)==NVGA_ST_INVALID); assert(H_(1,4)==NVGA_ST_INVALID);
 SEM=9; assert(H_(1,3)==NVGA_ST_BUSY); SEM=10; Rread=1; assert(H_(1,3)==NVGA_ST_BUSY); Rread=0; uint32_t g=p->gen;
 assert(!H_(1,3)&&!p->holds[0].id&&p->gen==g+1&&Nun==1); assert(H_(1,3)==NVGA_ST_INVALID);
 open_(); g=p->gen; assert(!H_(1,3)&&!p->holds[0].id&&p->gen==g+1);
 open_(); r.sem_client=(uint32_t)-1; r.sem_object=0; assert(H_(1,4)==NVGA_ST_INVALID); r.sem_client=0; r.sem_object=1; assert(H_(1,4)==NVGA_ST_INVALID);
 r.sem_object=0; Rfd=0; assert(H_(1,4)==NVGA_ST_NOT_OWNER); Rfd=1;
 BE.sem_ref_fd=0; assert(H_(1,4)==NVGA_ST_UNSUPPORTED); BE.sem_ref_fd=m_reffd;
 Rffd=NVGA_ST_UNSUPPORTED; assert(H_(1,4)==NVGA_ST_UNSUPPORTED); Rffd=5; assert(H_(1,4)==NVGA_ST_RM&&!p->holds[0].armed); Rffd=0;
 T=666; r.value=20; assert(!H_(1,4)&&p->holds[0].armed==1&&p->holds[0].value==20&&p->holds[0].t_arm==666&&p->holds[0].sem_ref==700);
 p->holds[0].id=0; assert(H_(1,9)==NVGA_ST_INVALID);
 for(int k=0;k<32;k++){p->holds[k].id=900+k;p->holds[k].task=1;p->holds[k].armed=0;}
 assert(H_(1,1)==NVGA_ST_LIMIT);
 memset(p->holds,0,sizeof p->holds); p->compositor_owned=1; assert(H_(1,1)==NVGA_ST_COMPOSITOR&&G.stats.holds_refused_compositor==1&&!p->holds[0].id);
 nvga_compositor(&G,1,1); assert(!H_(1,1));
}
