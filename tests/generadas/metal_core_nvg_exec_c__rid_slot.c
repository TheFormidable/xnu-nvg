// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de rid_slot (metal/core/nvg_exec.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/core/nvg_exec.c"

int main(void){ struct nvg_rid_table *t=nvg_rid_table_create(4); assert(t); int o; nvg_rid a=nvg_rid_alloc(t,&o), b=nvg_rid_alloc(t,&o); uint32_t s=99;
 assert(rid_slot(t,a,&s)==0 && s==0); assert(rid_slot(t,b,&s)==0 && s==1); s=99;
 assert(rid_slot(t,a&~0xffffffffull,&s)==-1); assert(rid_slot(t,(a&~0xffffffffull)|5,&s)==-1); assert(rid_slot(t,(a&~0xffffffffull)|3,&s)==-1);
 assert(rid_slot(t,a+(1ull<<32),&s)==-1); assert(s==99);
 nvg_rid c=nvg_rid_alloc(t,&o), d=nvg_rid_alloc(t,&o); assert(rid_slot(t,d,&s)==0 && s==3); assert(c);
 nvg_rid_free(t,a,5); assert(rid_slot(t,a,&s)==-1); }
