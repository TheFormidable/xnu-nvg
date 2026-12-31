// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvga_ws_fill (kernel/accel/kext/nvga_wsurf_plan.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/accel/kext/nvga_wsurf_plan.h"

#include <assert.h>
#include <string.h>
#define F NVGA_WS_FOURCC('B','G','R','A')
static struct nvga_ws_plane d={80,40,400,F,20000};
static struct nvga_ws_op o; static int c;
static int run(int x,int y,int w,int h){int16_t r[6]={9,9,x,y,w,h}; memset(&o,0xaa,sizeof o); c=7; return nvga_ws_fill(r,&d,&o,&c);}
#define OP(dof,wb,l,cl) assert(o.src_off==0&&o.dst_off==(dof)&&o.width_bytes==(wb)&&o.lines==(l)&&c==(cl))
int main(void){
 assert(run(3,4,10,5)==0); OP(1612,40,5,0);
 assert(run(-2,0,10,5)==0); OP(0,32,5,1);
 assert(run(0,-2,10,5)==0); OP(0,40,3,1);
 assert(run(75,0,10,5)==0); OP(300,20,5,1);
 assert(run(0,38,10,5)==0); OP(15200,40,2,1);
 assert(run(0,0,0,5)==NVGA_WS_EMPTY); assert(run(0,0,5,0)==NVGA_WS_EMPTY);
 assert(run(0,0,-3,5)==NVGA_WS_EMPTY); assert(run(0,0,5,-3)==NVGA_WS_EMPTY);
 assert(run(80,0,5,5)==NVGA_WS_EMPTY); assert(run(0,40,5,5)==NVGA_WS_EMPTY);
 d.bytes=39*400+319; assert(run(0,0,5,5)==NVGA_WS_GEOMETRY);
 d.bytes=39*400+320; assert(run(0,0,5,5)==0);
 d.format=NVGA_WS_FOURCC('R','G','B','A'); assert(run(0,0,5,5)==NVGA_WS_FORMAT);
}
