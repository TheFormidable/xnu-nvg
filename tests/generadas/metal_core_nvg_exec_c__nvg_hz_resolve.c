// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_hz_resolve (metal/core/nvg_exec.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/core/nvg_exec.c"

#include <assert.h>
static struct nvg_hz*Q;
static int SH(void*c,nvg_rid r,uint32_t*m,uint32_t*l){(void)c;return nvg_hz_shape(Q,r,m,l);}
static struct nvg_hz_image_barrier ib[16];
int main(void){
 struct nvg_hz_barriers b={0};b.image=ib;b.image_cap=16;
 Q=nvg_hz_create();nvg_hz_add_buffer(Q,100);nvg_hz_add_image(Q,10,1,2,0);
 struct nvg_hz*c=nvg_hz_create_local(SH,0),*c2=nvg_hz_create_local(SH,0);
 assert(nvg_hz_resolve(c,c2,&b)==-1&&nvg_hz_resolve(Q,Q,&b)==-1);
 struct nvg_hz_use w={100,0,0,0,0,NVG_STAGE_COMPUTE_SHADER,NVG_ACCESS_SHADER_WRITE,0};
 assert(!nvg_hz_point(Q,&w,1,&b));
 struct nvg_hz_use u[2]={{100,0,0,0,0,NVG_STAGE_TRANSFER,NVG_ACCESS_TRANSFER_READ,0},{10,0,1,0,2,NVG_STAGE_FRAGMENT_SHADER,NVG_ACCESS_SHADER_READ,5}};
 assert(!nvg_hz_point(c,u,2,&b));
 b.image_cap=0;b.src_stages=99;
 assert(nvg_hz_resolve(Q,c,&b)==1&&b.image_needed==2&&nvg_hz_layout(Q,10,0,0)==0);
 b.image_cap=16;
 assert(!nvg_hz_resolve(Q,c,&b)&&b.image_count==1&&b.image_needed==1&&ib[0].layer_count==2&&ib[0].new_layout==5);
 assert(b.src_stages==NVG_STAGE_COMPUTE_SHADER&&b.dst_stages==NVG_STAGE_TRANSFER&&b.src_access==NVG_ACCESS_SHADER_WRITE);
 assert(nvg_hz_layout(Q,10,0,1)==5);
 struct hz_sub*s=&hz_find(Q,100)->sub[0];assert(s->has_write&&s->w_access==NVG_ACCESS_SHADER_WRITE&&s->first==0&&(s->r_stages&NVG_STAGE_TRANSFER));
 nvg_hz_add_buffer(Q,101);struct nvg_hz_use x={101,0,0,0,0,1,1,0};assert(!nvg_hz_point(c2,&x,1,&b));
 nvg_hz_remove(Q,101);assert(nvg_hz_resolve(Q,c2,&b)==-1);
 nvg_hz_destroy(c);nvg_hz_destroy(c2);nvg_hz_destroy(Q);return 0;}
