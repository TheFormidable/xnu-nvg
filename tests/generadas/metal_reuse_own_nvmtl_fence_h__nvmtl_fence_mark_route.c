// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvmtl_fence_mark_route (metal/reuse-own/nvmtl_fence.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/reuse-own/nvmtl_fence.h"

int main(void){static nvmtl_fence_legacy L;nvmtl_fence_thread t={1,{5}};
 assert(nvmtl_fence_mark_route(&L,&t,0,1)==1);assert(nvmtl_fence_mark_route(&L,&t,0,0)==1);
 assert(nvmtl_fence_mark_route(&L,&t,5,1)==0);assert(nvmtl_fence_mark_route(&L,&t,6,1)==1);assert(nvmtl_fence_mark_route(&L,0,5,1)==1);
 assert(nvmtl_fence_mark_route(&L,&t,5,0)==0&&L.n==0);
 L.n=3;L.sid[0]=1;L.sid[1]=2;L.sid[2]=3;
 assert(nvmtl_fence_mark_route(&L,&t,1,0)==1&&L.n==2&&L.sid[0]==3&&L.sid[1]==2);
 assert(nvmtl_fence_mark_route(&L,&t,1,0)==0&&L.n==2);
 assert(nvmtl_fence_mark_route(&L,&t,2,0)==1&&L.n==1);
 L.overflow=1;assert(nvmtl_fence_mark_route(&L,&t,9,0)==1&&L.n==1);
 static struct{nvmtl_fence_legacy L;uint32_t x[4];}y;y.L.n=70;y.x[0]=y.x[1]=42;assert(nvmtl_fence_mark_route(&y.L,0,42,0)==0);
 return 0;}
