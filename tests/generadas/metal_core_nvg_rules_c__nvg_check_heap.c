// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_check_heap (metal/core/nvg_rules.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/core/nvg_rules.c"

static void chk(uint32_t t,uint32_t s,uint64_t z,uint32_t p,int v,const char*w){struct nvg_heap_desc d={t,s,z,p};struct nvg_check c=nvg_check_heap(&d);assert((int)c.verdict==v);assert(strstr(c.why,w));}
int main(void){
 chk(0,0,1,0,0,"ok"); chk(1,2,100,0,0,"ok"); chk(2,2,100,102,0,"ok");
 chk(3,0,1,0,1,"HeapType"); chk(0,4,1,0,1,"StorageMode"); chk(0,0,0,0,1,"zero");
 chk(0,3,1,0,2,"Memoryless"); chk(2,2,1,101,2,"16"); chk(2,2,1,103,3,"256"); chk(2,2,1,0,1,"unknown");
 chk(2,0,1,102,1,"Private"); return 0;}
