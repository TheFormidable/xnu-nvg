// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de hz_eval (metal/core/nvg_exec.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/core/nvg_exec.c"

static struct hz_res R; static struct hz_sub S; static struct hz_pending P; static struct hz_step O;
static void go(int mips,uint32_t st,uint32_t lay){ R.mips=mips; hz_eval(&R,&S,&P,&O); }
static void rs(void){ memset(&S,0,sizeof S); memset(&P,0,sizeof P); memset(&O,0xab,sizeof O); P.stages=8; P.access=NVG_ACCESS_SHADER_READ; }
int main(void){ const uint64_t W=NVG_ACCESS_SHADER_WRITE, Rd=NVG_ACCESS_SHADER_READ;
 /* layout transition, write */
 rs(); S.layout=1; P.layout=2; P.access=W|Rd; S.has_write=1; S.w_stages=1; S.w_access=NVG_ACCESS_TRANSFER_WRITE; S.r_stages=2; go(1,0,0);
 assert(O.image_barrier==1 && O.old_layout==1 && O.src_stages==3 && O.src_access==NVG_ACCESS_TRANSFER_WRITE && O.dst_stages==8 && O.dst_access==(W|Rd));
 assert(O.next.layout==2 && O.next.has_write==1 && O.next.w_stages==8 && O.next.w_access==W && O.next.r_stages==0 && O.next.vis_stages==0 && O.next.vis_access==0 && O.next.wrote==1);
 /* transition for read, no prior write */
 rs(); S.layout=0; P.layout=5; S.w_access=W; go(1,0,0); assert(O.image_barrier && O.src_access==0 && O.next.w_access==0 && O.next.r_stages==8 && O.next.vis_stages==8 && O.next.vis_access==Rd && !O.next.wrote);
 /* buffer: layout ignored */
 rs(); P.layout=5; go(0,0,0); assert(!O.image_barrier && !O.src_stages && !O.dst_stages && O.next.r_stages==8 && !O.next.has_write);
 /* image same layout read, no write */
 rs(); S.layout=P.layout=5; S.r_stages=2; go(1,0,0); assert(!O.image_barrier && !O.src_stages && !O.src_access && O.next.r_stages==10);
 /* first write, nothing before */
 rs(); P.access=W; go(0,0,0); assert(!O.src_stages && !O.dst_stages && !O.dst_access && O.next.has_write==1 && O.next.w_stages==8 && O.next.w_access==W && O.next.wrote==1 && !O.next.r_stages);
 /* WAR */
 rs(); P.access=W; S.r_stages=2; S.w_access=NVG_ACCESS_TRANSFER_WRITE; S.vis_stages=2; S.vis_access=Rd; go(0,0,0);
 assert(O.src_stages==2 && O.src_access==0 && O.dst_stages==8 && O.dst_access==W && !O.next.r_stages && !O.next.vis_stages && !O.next.vis_access);
 /* WAW */
 rs(); P.access=W|Rd; S.has_write=1; S.w_stages=1; S.w_access=NVG_ACCESS_TRANSFER_WRITE; go(0,0,0);
 assert(O.src_stages==1 && O.src_access==NVG_ACCESS_TRANSFER_WRITE && O.dst_stages==8 && O.dst_access==(W|Rd) && O.next.w_access==W);
 /* RAW invisible */
 rs(); S.has_write=1; S.w_stages=1; S.w_access=W; S.vis_stages=2; S.vis_access=NVG_ACCESS_UNIFORM_READ; go(0,0,0);
 assert(O.src_stages==1 && O.src_access==W && O.dst_stages==10 && O.dst_access==(Rd|NVG_ACCESS_UNIFORM_READ) && O.next.vis_stages==10 && O.next.vis_access==O.dst_access && O.next.r_stages==8 && O.next.has_write==1);
 /* only stage new / only access new / both visible */
 rs(); S.has_write=1; S.w_stages=1; S.w_access=W; S.vis_stages=2; S.vis_access=Rd; go(0,0,0); assert(O.src_stages==1 && O.dst_stages==10);
 rs(); S.has_write=1; S.w_stages=1; S.w_access=W; S.vis_stages=8; S.vis_access=NVG_ACCESS_UNIFORM_READ; go(0,0,0); assert(O.src_stages==1);
 rs(); S.has_write=1; S.w_stages=1; S.w_access=W; S.vis_stages=8; S.vis_access=Rd; go(0,0,0); assert(!O.src_stages && !O.src_access && !O.dst_stages && O.next.vis_stages==8); }
