// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de hz_resolve_pass (metal/core/nvg_exec.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/core/nvg_exec.c"

static int shape(void*c,nvg_rid r,uint32_t*m,uint32_t*l){ return nvg_hz_shape(c,r,m,l); }
int main(void){ const uint64_t W=NVG_ACCESS_SHADER_WRITE, Rd=NVG_ACCESS_SHADER_READ;
 struct nvg_hz *q=nvg_hz_create(); assert(!hz_add(q,10,2,3,1)); assert(!hz_add(q,11,0,0,0));
 struct nvg_hz *cb=nvg_hz_create_local(shape,q); assert(!hz_add(cb,10,2,3,0)); assert(!hz_add(cb,11,0,0,0));
 struct hz_res *l10=hz_find(cb,10), *l11=hz_find(cb,11), *q10=hz_find(q,10), *q11=hz_find(q,11);
 struct nvg_hz_image_barrier im[8]; struct nvg_hz_barriers o; memset(&o,0,sizeof o); o.image=im; o.image_cap=8;
 /* nothing used */
 q11->sub[0].has_write=1; assert(hz_resolve_pass(q,cb,&o,0)==0 && !o.image_needed && !o.src_stages);
 /* image sub 5 = mip 1 layer 2: transition 1 -> 5 */
 struct hz_sub *ls=&l10->sub[5]; ls->first=1; ls->first_stages=8; ls->first_access=Rd; ls->first_layout=5; ls->layout=5; ls->r_stages=8;
 q10->sub[5].has_write=1; q10->sub[5].w_stages=1; q10->sub[5].w_access=W;
 /* buffer RAW */
 struct hz_sub *lb=&l11->sub[0]; lb->first=1; lb->first_stages=4; lb->first_access=Rd; lb->r_stages=4;
 q11->sub[0].w_stages=2; q11->sub[0].w_access=W;
 assert(hz_resolve_pass(q,cb,&o,0)==0);
 assert(o.image_needed==1 && im[0].rid==10 && im[0].base_mip==1 && im[0].base_layer==2 && im[0].mip_count==1 && im[0].layer_count==1 && im[0].old_layout==1 && im[0].new_layout==5 && im[0].src_stages==1 && im[0].src_access==W && im[0].dst_stages==8 && im[0].dst_access==Rd);
 assert(o.src_stages==2 && o.src_access==W && o.dst_stages==4 && o.dst_access==Rd);
 assert(q10->sub[5].layout==1 && !q11->sub[0].vis_stages);
 q10->sub[5].pt_serial=7; q10->sub[5].pt_index=3; lb->first_stages=4; lb->r_stages=64; lb->vis_stages=0;
 assert(hz_resolve_pass(q,cb,&o,1)==0);
 struct hz_sub *a=&q10->sub[5]; assert(a->layout==5 && a->pt_serial==7 && a->pt_index==3 && !a->first && !a->first_stages && !a->first_access && !a->first_layout);
 struct hz_sub *b=&q11->sub[0]; assert(b->has_write==1 && b->w_stages==2 && b->w_access==W && b->r_stages==(4|64) && b->vis_stages==4 && b->vis_access==Rd && !b->first);
 /* command buffer wrote: copied */
 memset(lb,0,sizeof *lb); lb->first=1; lb->has_write=1; lb->w_stages=32; lb->w_access=W; assert(hz_resolve_pass(q,cb,&o,1)==0); assert(b->w_stages==32 && !b->first && b->r_stages==0);
 memset(lb,0,sizeof *lb); lb->first=2; lb->w_stages=128; assert(hz_resolve_pass(q,cb,&o,1)==0); assert(b->w_stages==128 && !b->has_write);
 /* shape mismatch / unknown */
 q10->mips=1; assert(hz_resolve_pass(q,cb,&o,0)==-1); q10->mips=2; q10->layers=2; assert(hz_resolve_pass(q,cb,&o,0)==-1); q10->layers=3;
 nvg_hz_remove(q,11); assert(hz_resolve_pass(q,cb,&o,0)==-1);
 nvg_hz_remove(cb,11); assert(hz_resolve_pass(q,cb,&o,0)==0); }
