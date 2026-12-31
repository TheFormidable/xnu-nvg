// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_hz_point (metal/core/nvg_exec.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/core/nvg_exec.c"

#include <assert.h>
static int SH(void*c,nvg_rid r,uint32_t*m,uint32_t*l){(void)c;if(r>=1000)return -1;if(r<100){*m=2;*l=2;}else{*m=0;*l=7;}return 0;}
static struct nvg_hz_image_barrier ib[16];
#define BUF(r,s,a) ((struct nvg_hz_use){r,0,0,0,0,s,a,0})
#define IMG(r,bm,mc,bl,lc,s,a,l) ((struct nvg_hz_use){r,bm,mc,bl,lc,s,a,l})
int main(void){
 struct nvg_hz*h=nvg_hz_create();struct nvg_hz_barriers b={0};b.image=ib;b.image_cap=16;
 nvg_hz_add_buffer(h,100);nvg_hz_add_buffer(h,101);nvg_hz_add_image(h,10,3,2,0);
 struct nvg_hz_use u[4];
 u[0]=BUF(100,NVG_STAGE_COMPUTE_SHADER,NVG_ACCESS_SHADER_WRITE);
 assert(!nvg_hz_point(h,u,1,&b)&&!b.src_stages&&!b.image_needed&&h->serial==1);
 u[0]=BUF(100,NVG_STAGE_TRANSFER,NVG_ACCESS_TRANSFER_READ);
 assert(!nvg_hz_point(h,u,1,&b)&&b.src_stages==NVG_STAGE_COMPUTE_SHADER&&b.src_access==NVG_ACCESS_SHADER_WRITE&&b.dst_stages==NVG_STAGE_TRANSFER&&b.dst_access==NVG_ACCESS_TRANSFER_READ&&h->serial==2);
 assert(!nvg_hz_point(h,u,1,&b)&&!b.src_stages&&!b.dst_stages);
 u[0]=BUF(999,1,1);assert(nvg_hz_point(h,u,1,&b)==-1);
 u[0]=IMG(10,0,3,0,2,NVG_STAGE_FRAGMENT_SHADER,NVG_ACCESS_SHADER_READ,5);
 assert(!nvg_hz_point(h,u,1,&b)&&b.image_count==1&&ib[0].mip_count==3&&ib[0].layer_count==2&&ib[0].old_layout==0&&ib[0].new_layout==5);
 u[0]=IMG(10,1,2,1,1,NVG_STAGE_TRANSFER,NVG_ACCESS_TRANSFER_WRITE,7);
 assert(!nvg_hz_point(h,u,1,&b)&&b.image_count==1&&ib[0].base_mip==1&&ib[0].mip_count==2&&ib[0].base_layer==1&&ib[0].layer_count==1);
 assert(nvg_hz_layout(h,10,0,1)==5&&nvg_hz_layout(h,10,1,0)==5&&nvg_hz_layout(h,10,1,1)==7&&nvg_hz_layout(h,10,2,1)==7);
 uint32_t bad[][4]={{0,0,0,1},{0,1,0,0},{3,1,0,1},{0,4,0,1},{2,2,0,1},{0,1,2,1},{0,1,0,3},{0,1,1,2},{4,1,0,1},{0,1,3,1}};
 for(int i=0;i<10;i++){u[0]=IMG(10,bad[i][0],bad[i][1],bad[i][2],bad[i][3],1,1,1);assert(nvg_hz_point(h,u,1,&b)==-1);}
 u[0]=IMG(10,0,1,0,1,1,1,0);assert(nvg_hz_point(h,u,1,&b)==-1);
 u[0]=BUF(101,NVG_STAGE_COMPUTE_SHADER,NVG_ACCESS_SHADER_WRITE);assert(!nvg_hz_point(h,u,1,&b));
 u[0]=BUF(101,NVG_STAGE_TRANSFER,NVG_ACCESS_TRANSFER_READ);u[1]=BUF(101,NVG_STAGE_VERTEX_SHADER,NVG_ACCESS_UNIFORM_READ);
 assert(!nvg_hz_point(h,u,2,&b)&&b.dst_stages==(NVG_STAGE_TRANSFER|NVG_STAGE_VERTEX_SHADER)&&b.dst_access==(NVG_ACCESS_TRANSFER_READ|NVG_ACCESS_UNIFORM_READ));
 u[0]=IMG(10,0,1,0,1,1,NVG_ACCESS_SHADER_READ,5);u[1]=IMG(10,0,1,0,1,2,NVG_ACCESS_COLOR_ATTACHMENT_WRITE,2);
 assert(!nvg_hz_point(h,u,2,&b)&&nvg_hz_layout(h,10,0,0)==1&&b.image_count==1&&ib[0].dst_stages==3);
 u[0].layout=6;u[1].layout=7;assert(nvg_hz_point(h,u,2,&b)==-1);
 nvg_hz_add_image(h,11,1,2,0);
 u[0]=IMG(11,0,1,0,1,1,NVG_ACCESS_SHADER_READ,5);u[1]=IMG(11,0,1,1,1,1,NVG_ACCESS_SHADER_READ,6);
 b.image_cap=1;assert(nvg_hz_point(h,u,2,&b)==1&&b.image_needed==2&&nvg_hz_layout(h,11,0,0)==0);
 b.image_cap=2;assert(!nvg_hz_point(h,u,2,&b)&&b.image_count==2&&nvg_hz_layout(h,11,0,0)==5&&nvg_hz_layout(h,11,0,1)==6);
 nvg_hz_add_buffer(h,500);nvg_hz_remove(h,500);
 h->serial=UINT32_MAX;struct hz_res*r=hz_find(h,100);r->sub[0].pt_serial=1;r->sub[0].pt_index=12345;
 hz_find(h,10)->sub[5].pt_serial=1;hz_find(h,10)->sub[5].pt_index=999999;
 u[0]=BUF(100,NVG_STAGE_HOST,NVG_ACCESS_HOST_WRITE);u[1]=IMG(10,2,1,1,1,1,NVG_ACCESS_SHADER_READ,5);
 assert(!nvg_hz_point(h,u,2,&b)&&h->serial==1&&b.src_stages&&nvg_hz_layout(h,10,2,1)==5);
 static struct nvg_hz_use many[200];
 for(int i=0;i<200;i++){nvg_hz_add_buffer(h,200+i);many[i]=BUF(200+i,1,NVG_ACCESS_SHADER_WRITE);}
 assert(!nvg_hz_point(h,many,200,&b)&&h->pend_cap>=200);
 assert(!nvg_hz_point(h,many,200,&b)&&b.src_stages==1);
 nvg_hz_destroy(h);
 h=nvg_hz_create_local(SH,0);
 static struct nvg_hz_use lu[120];
 for(int i=0;i<120;i++)lu[i]=BUF(100+i,1,NVG_ACCESS_SHADER_READ);
 assert(!nvg_hz_point(h,lu,120,&b)&&!b.src_stages&&nvg_hz_capacity(h)>64);
 u[0]=IMG(20,1,1,1,1,1,1,5);assert(!nvg_hz_point(h,u,1,&b)&&!b.image_needed);
 u[0]=BUF(1000,1,1);assert(nvg_hz_point(h,u,1,&b)==-1);
 u[0]=BUF(1,1,1);assert(nvg_hz_point(h,u,1,&b)==-1);
 u[0]=BUF(0,1,1);assert(nvg_hz_point(h,u,1,&b)==-1);
 nvg_hz_destroy(h);return 0;}
