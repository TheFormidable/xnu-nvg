// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvmtl_spv_reason (metal/reuse-own/nvmtl_surf_private.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/reuse-own/nvmtl_surf_private.h"

#include <assert.h>
int main(void){
 assert(nvmtl_spv_reason(0,1,1,4,64,1,0,0)==NVMTL_SPV_SHARE_OFF);
 assert(nvmtl_spv_reason(1,17,1,4,64,1,0,0)==NVMTL_SPV_LARGER);
 assert(nvmtl_spv_reason(1,16,1,4,64,1,0,0)==NVMTL_SPV_IMPORT);
 assert(nvmtl_spv_reason(1,16,2,4,64,1,0,0)==NVMTL_SPV_LARGER);
 assert(nvmtl_spv_reason(1,17,1,0,64,1,0,0)==NVMTL_SPV_LARGER);
 assert(nvmtl_spv_reason(1,16,1,0,64,1,0,0)==NVMTL_SPV_IMPORT);
 assert(nvmtl_spv_reason(1,64,1,1,64,1,0,0)==NVMTL_SPV_IMPORT);
 assert(nvmtl_spv_reason(1,0x40000001u,1,4,64,1,0,0)==NVMTL_SPV_LARGER);
 assert(nvmtl_spv_reason(1,1,1,4,65,1,2,1)==NVMTL_SPV_ROW32);
 assert(nvmtl_spv_reason(1,1,1,4,64,1,NVMTL_SPV_STAGE_ALIAS,1)==NVMTL_SPV_ALIAS);
 assert(nvmtl_spv_reason(1,1,1,4,64,1,NVMTL_SPV_STAGE_NO_STORAGE,1)==NVMTL_SPV_NO_STORAGE);
 assert(nvmtl_spv_reason(1,1,1,4,64,1,NVMTL_SPV_STAGE_NOT_RT,1)==NVMTL_SPV_NOT_RT);
 assert(nvmtl_spv_reason(1,1,1,4,64,1,NVMTL_SPV_STAGE_NO_TILED,1)==NVMTL_SPV_NO_TILED);
 for(int s=0;s<2;s++){
  assert(nvmtl_spv_reason(1,1,1,4,64,1,s,1)==NVMTL_SPV_NO_FD);
  assert(nvmtl_spv_reason(1,1,1,4,64,1,s,2)==NVMTL_SPV_IMPORT);
  assert(nvmtl_spv_reason(1,1,1,4,64,1,s,3)==NVMTL_SPV_BUFFER);
  assert(nvmtl_spv_reason(1,1,1,4,64,1,s,0)==NVMTL_SPV_IMPORT);}
 return 0;}
