// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_rid_retire (metal/core/nvg_exec.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/core/nvg_exec.c"

#include <assert.h>
int main(void){int x;
 struct nvg_rid_table*t=nvg_rid_table_create(3);
 nvg_rid a=nvg_rid_alloc(t,&x),b=nvg_rid_alloc(t,&x),c=nvg_rid_alloc(t,&x);
 nvg_rid_free(t,a,5);nvg_rid_free(t,b,10);nvg_rid_free(t,c,7);
 assert(nvg_rid_retire(t,4)==0&&t->parked==3&&t->nfree==0);
 assert(nvg_rid_retire(t,7)==2&&t->parked==1&&t->nfree==2&&t->parklist[0]==1);
 assert(t->state[0]==0&&t->state[2]==0&&t->state[1]==2&&t->epoch[0]==2&&t->epoch[2]==2&&t->epoch[1]==1);
 assert(t->freelist[0]==0&&t->freelist[1]==2);
 assert(nvg_rid_retire(t,100)==1&&t->parked==0&&t->nfree==3&&t->epoch[1]==2);
 nvg_rid d=nvg_rid_alloc(t,&x);uint32_t s=(uint32_t)d-1;
 t->epoch[s]=UINT32_MAX;d=((uint64_t)UINT32_MAX<<32)|(s+1);
 assert(!nvg_rid_free(t,d,0));assert(nvg_rid_retire(t,0)==1&&t->epoch[s]==1);
 nvg_rid_table_destroy(t);return 0;}
