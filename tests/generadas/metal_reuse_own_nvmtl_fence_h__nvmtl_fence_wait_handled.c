// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvmtl_fence_wait_handled (metal/reuse-own/nvmtl_fence.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/reuse-own/nvmtl_fence.h"

int main(void){
 assert(nvmtl_fence_wait_handled(0,1,0)==1);assert(nvmtl_fence_wait_handled(1,1,20000)==0);assert(nvmtl_fence_wait_handled(NVMTL_FENCE_ST_OFF,1,20000)==0);
 uint32_t r[4]={0,2,3,4};for(int i=0;i<4;i++){assert(nvmtl_fence_wait_handled(0,r[i],9999)==0);assert(nvmtl_fence_wait_handled(0,r[i],10000)==1);assert(nvmtl_fence_wait_handled(0,r[i],50000)==1);}
 assert(!nvmtl_fence_wait_handled(0,5,50000));assert(!nvmtl_fence_wait_handled(0,6,50000));assert(!nvmtl_fence_wait_handled(0,99,50000));
 return 0;}
