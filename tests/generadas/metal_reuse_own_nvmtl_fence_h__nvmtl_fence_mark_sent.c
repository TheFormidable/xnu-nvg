// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvmtl_fence_mark_sent (metal/reuse-own/nvmtl_fence.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/reuse-own/nvmtl_fence.h"

int main(void){static nvmtl_fence_legacy L;
 nvmtl_fence_mark_sent(&L,0,0);nvmtl_fence_mark_sent(&L,5,1);assert(L.n==0&&!L.overflow);
 nvmtl_fence_mark_sent(&L,5,0);nvmtl_fence_mark_sent(&L,5,0);assert(L.n==1&&L.sid[0]==5);
 for(uint32_t i=6;i<69;i++)nvmtl_fence_mark_sent(&L,i,0);
 assert(L.n==64&&!L.overflow&&L.sid[63]==68);
 nvmtl_fence_mark_sent(&L,68,0);assert(!L.overflow);
 nvmtl_fence_mark_sent(&L,100,0);assert(L.n==64&&L.overflow==1);
 return 0;}
