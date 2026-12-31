// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de hz_merge_mips (metal/core/nvg_exec.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/core/nvg_exec.c"

static struct nvg_hz_image_barrier B(uint32_t mip,uint32_t mc,uint32_t l,uint32_t lc){ struct nvg_hz_image_barrier b={9,mip,mc,l,lc,1,2,3,4,5,6}; return b; }
int main(void){ struct nvg_hz_image_barrier v[5];
 assert(hz_merge_mips(v,0)==0);
 v[0]=B(0,1,0,2); v[1]=B(1,1,0,2); v[2]=B(2,1,0,2); assert(hz_merge_mips(v,3)==1 && v[0].mip_count==3 && v[0].base_mip==0);
 v[0]=B(0,1,0,2); v[1]=B(2,1,0,2); assert(hz_merge_mips(v,2)==2 && v[1].base_mip==2 && v[0].mip_count==1);
 v[0]=B(0,1,0,2); v[1]=B(1,1,1,2); assert(hz_merge_mips(v,2)==2);
 v[0]=B(0,1,0,2); v[1]=B(1,1,0,3); assert(hz_merge_mips(v,2)==2);
 v[0]=B(0,1,0,2); v[1]=B(1,1,0,2); v[1].rid=1; assert(hz_merge_mips(v,2)==2);
 v[0]=B(0,1,0,1); v[1]=B(0,1,1,1); v[2]=B(1,1,1,1); assert(hz_merge_mips(v,3)==2 && v[1].base_layer==1 && v[1].mip_count==2 && v[0].mip_count==1); }
