// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de hz_same (metal/core/nvg_exec.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/core/nvg_exec.c"

int main(void){ struct nvg_hz_image_barrier a={2,0,1,0,1,3,4,5,6,7,8}, b=a; assert(hz_same(&a,&b)==1);
 b.base_mip=3; b.mip_count=4; b.base_layer=5; b.layer_count=6; assert(hz_same(&a,&b)==1);
#define T(f) b=a; b.f++; assert(hz_same(&a,&b)==0); b.f-=2; assert(hz_same(&a,&b)==0);
 T(rid) T(src_stages) T(src_access) T(dst_stages) T(dst_access) T(old_layout) T(new_layout) }
