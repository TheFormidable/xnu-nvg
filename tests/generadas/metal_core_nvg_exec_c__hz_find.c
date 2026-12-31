// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de hz_find (metal/core/nvg_exec.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/core/nvg_exec.c"

int main(void){ struct nvg_hz h; memset(&h,0,sizeof h); struct hz_res tab[8]; memset(tab,0,sizeof tab); h.tab=tab; h.cap=8;
 nvg_rid r=100; size_t s=hz_hash(r,8); assert(hz_find(&h,r)==NULL); tab[s].rid=r; assert(hz_find(&h,r)==&tab[s]);
 assert(hz_find(&h,0)==NULL); assert(hz_find(&h,HZ_TOMB)==NULL);
 tab[s].rid=HZ_TOMB; tab[(s+1)&7].rid=55; tab[(s+2)&7].rid=r; assert(hz_find(&h,r)==&tab[(s+2)&7]);
 for(int i=0;i<8;i++) tab[i].rid=200+i; assert(hz_find(&h,r)==NULL);
 for(int i=0;i<8;i++){ for(int j=0;j<8;j++) tab[j].rid=200+j; tab[i].rid=r; assert(hz_find(&h,r)==&tab[i]); }
 for(int j=0;j<8;j++) tab[j].rid=HZ_TOMB; assert(hz_find(&h,r)==NULL); assert(hz_find(&h,HZ_TOMB)==NULL);
 memset(tab,0,sizeof tab); tab[(s+1)&7].rid=r; assert(hz_find(&h,r)==NULL); assert(hz_find(&h,0)==NULL); }
