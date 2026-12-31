// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvmtl_spv_first (metal/reuse-own/nvmtl_surf_private.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/reuse-own/nvmtl_surf_private.h"

#include <assert.h>
int main(void){
 uint32_t s=0;
 assert(nvmtl_spv_first(0,0)==0);
 assert(nvmtl_spv_first(&s,0)==1); assert(s==1); assert(nvmtl_spv_first(&s,0)==0);
 assert(nvmtl_spv_first(&s,10)==1); assert(s==(1u|1u<<10)); assert(nvmtl_spv_first(&s,10)==0);
 assert(nvmtl_spv_first(&s,3)==1); assert(s==(1u|8u|1u<<10));
 assert(nvmtl_spv_first(&s,-1)==0); assert(nvmtl_spv_first(&s,11)==0); assert(s==(1u|8u|1u<<10));
 return 0;}
