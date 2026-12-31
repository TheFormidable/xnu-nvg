// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de hz_step_local (metal/core/nvg_exec.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/core/nvg_exec.c"

static struct hz_res R; static struct hz_sub S; static struct hz_pending P; static struct hz_step O;
static void rs(void){ memset(&S,0,sizeof S); memset(&P,0,sizeof P); memset(&O,0xab,sizeof O); P.stages=8; P.access=NVG_ACCESS_SHADER_READ; R.mips=0; }
int main(void){ const uint64_t W=NVG_ACCESS_SHADER_WRITE, Rd=NVG_ACCESS_SHADER_READ;
 rs(); R.mips=1; P.layout=5; hz_step_local(&R,&S,&P,&O); assert(!O.image_barrier && !O.src_stages && !O.dst_stages && O.next.first==1 && O.next.first_stages==8 && O.next.first_access==Rd && O.next.first_layout==5 && O.next.layout==5 && O.next.r_stages==8 && !O.next.has_write && !O.next.wrote);
 /* second read same layout */
 rs(); R.mips=1; S.first=1; S.layout=P.layout=5; S.first_stages=2; S.first_access=NVG_ACCESS_UNIFORM_READ; S.first_layout=5; S.r_stages=2; hz_step_local(&R,&S,&P,&O);
 assert(O.next.first==1 && O.next.first_stages==10 && O.next.first_access==(Rd|NVG_ACCESS_UNIFORM_READ) && O.next.r_stages==10 && !O.image_barrier && !O.src_stages);
 /* buffer: layout difference ignored */
 rs(); S.first=1; P.layout=5; S.layout=1; hz_step_local(&R,&S,&P,&O); assert(O.next.first==1);
 /* first write */
 rs(); P.access=W; hz_step_local(&R,&S,&P,&O); assert(!O.src_stages && O.next.first==2 && O.next.has_write==1 && O.next.w_stages==8 && O.next.w_access==W && O.next.r_stages==0 && O.next.vis_stages==0 && O.next.vis_access==0 && O.next.wrote==1 && O.next.first_access==W);
 /* write after reads: barrier */
 rs(); S.first=1; S.r_stages=2; P.access=W; hz_step_local(&R,&S,&P,&O); assert(O.next.first==2 && O.src_stages==2 && O.dst_stages==8);
 /* read with another layout */
 rs(); R.mips=1; S.first=1; S.layout=1; P.layout=5; hz_step_local(&R,&S,&P,&O); assert(O.next.first==2 && O.image_barrier);
 /* after write */
 rs(); S.first=2; S.has_write=1; S.w_stages=1; S.w_access=W; hz_step_local(&R,&S,&P,&O); assert(O.next.first==2 && O.src_stages==1);
}
