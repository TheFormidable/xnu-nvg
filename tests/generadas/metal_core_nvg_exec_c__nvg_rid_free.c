// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_rid_free (metal/core/nvg_exec.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/core/nvg_exec.c"

#include <assert.h>
int main(void){int x,y;
 struct nvg_rid_table*t=nvg_rid_table_create(3);
 nvg_rid a=nvg_rid_alloc(t,&x),b=nvg_rid_alloc(t,&y);
 assert(nvg_rid_free(t,0,1)==-1&&nvg_rid_free(t,(1ull<<32)|9,1)==-1&&nvg_rid_free(t,(2ull<<32)|1,1)==-1&&nvg_rid_free(t,(1ull<<32)|3,1)==-1);
 assert(t->parked==0&&t->live==2);
 assert(nvg_rid_free(t,b,7)==0);
 assert(t->state[1]==2&&t->obj[1]==0&&t->until[1]==7&&t->live==1&&t->parked==1&&t->parklist[0]==1);
 assert(!nvg_rid_lookup(t,b)&&nvg_rid_free(t,b,9)==-1&&t->until[1]==7);
 assert(nvg_rid_free(t,a,8)==0&&t->parklist[1]==0&&t->parked==2&&t->live==0&&t->until[0]==8);
 nvg_rid_table_destroy(t);return 0;}
