// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_heap_alloc_ (metal/core/nvg_sparse.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/core/nvg_sparse.c"

#include <assert.h>
int main(void){
 struct nvg_sparse_heap *h=nvg_sparse_heap_create(8ull*65536);
 assert(nvg_heap_alloc_(h,0)==NVG_NO_PAGE); assert(nvg_heap_alloc_(h,9)==NVG_NO_PAGE);
 assert(nvg_heap_alloc_(h,3)==0); assert(h->free==5 && h->hint==3);
 assert(h->used[0]&&h->used[2]&&!h->used[3]);
 assert(nvg_heap_alloc_(h,5)==3); assert(h->free==0 && h->hint==0);
 assert(nvg_heap_alloc_(h,1)==NVG_NO_PAGE);
 nvg_heap_free_(h,1,2); /* pages 1,2 */
 assert(nvg_heap_alloc_(h,2)==1); assert(h->hint==3);
 nvg_heap_free_(h,0,8); h->hint=4;
 assert(nvg_heap_alloc_(h,2)==4); assert(h->hint==6);
 assert(nvg_heap_alloc_(h,2)==6); assert(h->hint==0);
 assert(nvg_heap_alloc_(h,4)==0); assert(h->free==0);
 /* wrap: second pass before hint */
 nvg_heap_free_(h,0,3); h->hint=5;
 assert(nvg_heap_alloc_(h,3)==0); assert(h->hint==3);
 /* fragmented: enough free, no run */
 nvg_heap_free_(h,0,1); nvg_heap_free_(h,2,1);
 assert(h->free==2); assert(nvg_heap_alloc_(h,2)==NVG_NO_PAGE); assert(h->free==2);
 nvg_sparse_heap_destroy(h); return 0;}
