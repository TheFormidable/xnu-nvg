// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_heap_claim_ (metal/core/nvg_sparse.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/core/nvg_sparse.c"

#include <assert.h>
int main(void){
 struct nvg_sparse_heap *h=nvg_sparse_heap_create(8ull*65536);
 assert(nvg_heap_claim_(h,2,3)==1); assert(h->free==5); assert(!h->used[1]&&h->used[2]&&h->used[4]&&!h->used[5]);
 assert(nvg_heap_claim_(h,4,2)==0); assert(nvg_heap_claim_(h,0,3)==0); assert(h->free==5&&!h->used[0]&&!h->used[5]);
 assert(nvg_heap_claim_(h,5,3)==1); assert(h->free==2);
 assert(nvg_heap_claim_(h,0,2)==1); assert(h->free==0);
 nvg_heap_free_(h,0,8);
 assert(nvg_heap_claim_(h,9,0)==0); assert(nvg_heap_claim_(h,7,2)==0); assert(nvg_heap_claim_(h,0,9)==0);
 assert(nvg_heap_claim_(h,8,0)==1); assert(nvg_heap_claim_(h,1,0xffffffffu)==0); assert(h->free==8);
 assert(nvg_heap_claim_(h,0,8)==1); assert(h->free==0);
 nvg_sparse_heap_destroy(h); return 0;}
