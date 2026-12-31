// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvmtl_fence_hold_note (metal/reuse-own/nvmtl_fence.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/reuse-own/nvmtl_fence.h"

int main(void){nvmtl_fence_hold h;nvmtl_fence_hold_reset(&h);
 nvmtl_fence_hold_note(&h,0,1,1);assert(h.n==0);
 nvmtl_fence_hold_note(&h,5,1,3);assert(h.n==1&&h.sid[0]==5&&h.last[0]==3&&h.planes[0]==2);
 nvmtl_fence_hold_note(&h,5,0,2);assert(h.n==1&&h.last[0]==3&&h.planes[0]==3);
 nvmtl_fence_hold_note(&h,5,15,9);assert(h.last[0]==9&&h.planes[0]==0x83);
 nvmtl_fence_hold_note(&h,6,8,1);assert(h.n==2&&h.planes[1]==1&&h.last[1]==1&&h.sid[1]==6);
 for(uint32_t i=7;i<21;i++)nvmtl_fence_hold_note(&h,i,0,0);
 assert(h.n==16&&!h.overflow&&h.sid[15]==20);
 nvmtl_fence_hold_note(&h,20,2,4);assert(!h.overflow&&h.planes[15]==5&&h.last[15]==4);
 nvmtl_fence_hold_note(&h,99,0,0);assert(h.overflow==1&&h.n==16&&h.sid[15]==20);
 return 0;}
