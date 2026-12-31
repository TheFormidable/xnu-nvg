// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvmtl_fence_hold_last (metal/reuse-own/nvmtl_fence.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/reuse-own/nvmtl_fence.h"

int main(void){nvmtl_fence_hold h;nvmtl_fence_hold_reset(&h);uint32_t o[20];o[0]=77;
 assert(nvmtl_fence_hold_last(&h,0,o)==0&&o[0]==77);
 nvmtl_fence_hold_note(&h,5,0,1);nvmtl_fence_hold_note(&h,6,0,2);nvmtl_fence_hold_note(&h,7,0,1);
 assert(nvmtl_fence_hold_last(&h,1,o)==2&&o[0]==5&&o[1]==7);assert(nvmtl_fence_hold_last(&h,2,o)==1&&o[0]==6);assert(nvmtl_fence_hold_last(&h,3,o)==0);
 static struct{nvmtl_fence_hold h;uint32_t pad[64];}x;x.h.n=20;for(int i=0;i<16;i++){x.h.sid[i]=i+1;x.h.last[i]=0;}
 for(int i=0;i<20;i++)o[i]=0;assert(nvmtl_fence_hold_last(&x.h,0,o)==16&&o[15]==16&&o[16]==0);
 return 0;}
