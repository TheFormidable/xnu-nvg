// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvga_ws_copy (kernel/accel/kext/nvga_wsurf_plan.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/accel/kext/nvga_wsurf_plan.h"

#include <assert.h>
#include <string.h>
#define F NVGA_WS_FOURCC('B','G','R','A')
static struct nvga_ws_plane s={100,50,400,F,20000}, d={80,40,320,F,12800};
static struct nvga_ws_op o; static int c;
static int run(int a,int b,int x,int y,int w,int h){int16_t r[6]={a,b,x,y,w,h}; memset(&o,0,sizeof o); c=7; return nvga_ws_copy(r,&s,&d,&o,&c);}
#define OP(so,dof,wb,l,cl) assert(o.src_off==(so)&&o.dst_off==(dof)&&o.width_bytes==(wb)&&o.lines==(l)&&c==(cl))
int main(void){
 assert(run(1,2,3,4,10,5)==NVGA_WS_OK); OP(804,1292,40,5,0);
 assert(run(-2,0,3,0,10,5)==NVGA_WS_OK); OP(0,20,32,5,1);
 assert(run(3,0,-2,0,10,5)==0); OP(20,0,32,5,1);
 assert(run(0,-2,0,3,10,5)==0); OP(0,1600,40,3,1);
 assert(run(0,3,0,-2,10,5)==0); OP(2000,0,40,3,1);
 assert(run(95,0,0,0,10,5)==0); OP(380,0,20,5,1);
 assert(run(0,0,75,0,10,5)==0); OP(0,300,20,5,1);
 assert(run(0,48,0,0,10,5)==0); OP(19200,0,40,2,1);
 assert(run(0,0,0,38,10,5)==0); OP(0,12160,40,2,1);
 assert(run(0,0,0,0,0,5)==NVGA_WS_EMPTY); assert(run(0,0,0,0,5,0)==NVGA_WS_EMPTY);
 assert(run(0,0,0,0,-1,5)==NVGA_WS_EMPTY); assert(run(100,0,0,0,5,5)==NVGA_WS_EMPTY);
 assert(run(0,0,0,40,5,5)==NVGA_WS_EMPTY); assert(run(-5,0,0,0,5,5)==NVGA_WS_EMPTY);
 d.format=NVGA_WS_FOURCC('R','G','B','A'); assert(run(0,0,0,0,5,5)==NVGA_WS_FORMAT);
 s.format=d.format=123; assert(run(0,0,0,0,5,5)==NVGA_WS_FORMAT);
 s.format=d.format=F; s.bytes=19999; assert(run(0,0,0,0,5,5)==NVGA_WS_GEOMETRY);
 s.bytes=20000; d.pitch=319; assert(run(0,0,0,0,5,5)==NVGA_WS_GEOMETRY);
}
