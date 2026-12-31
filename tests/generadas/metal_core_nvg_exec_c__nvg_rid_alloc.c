// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_rid_alloc (metal/core/nvg_exec.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/core/nvg_exec.c"

#include <assert.h>
int main(void){int x,y;
 struct nvg_rid_table*t=nvg_rid_table_create(2);
 nvg_rid a=nvg_rid_alloc(t,&x);assert(a==((1ull<<32)|1)&&t->live==1&&t->state[0]==1&&t->obj[0]==&x&&t->nfree==1);
 nvg_rid b=nvg_rid_alloc(t,&y);assert(b==((1ull<<32)|2)&&nvg_rid_lookup(t,b)==&y&&nvg_rid_lookup(t,a)==&x&&nvg_rid_live(t)==2);
 assert(nvg_rid_alloc(t,&x)==0&&t->live==2);
 nvg_rid_free(t,a,0);nvg_rid_retire(t,0);
 nvg_rid c=nvg_rid_alloc(t,&y);assert(c==((2ull<<32)|1)&&nvg_rid_lookup(t,c)==&y);
 nvg_rid_table_destroy(t);return 0;}
