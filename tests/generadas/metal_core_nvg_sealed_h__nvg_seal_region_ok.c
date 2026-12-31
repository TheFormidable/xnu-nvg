// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_seal_region_ok (metal/core/nvg_sealed.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/core/nvg_sealed.h"

#include <assert.h>
static int ok(int p,int s,int x){struct nvg_seal_region r={0x1000,0x1000,p,s,x};return nvg_seal_region_ok(&r);}
int main(void){
 assert(ok(1,1,0)==1); assert(ok(1,2,0)==1); assert(ok(5,2,0)==1);
 assert(!ok(0,1,0)); assert(!ok(3,1,0)); assert(!ok(2,1,0)); assert(!ok(1,1,1)); assert(!ok(1,2,1));
 for(int s=-1;s<9;s++) if(s!=1&&s!=2) assert(!ok(1,s,0));
 assert(!ok(4,1,0));
 return 0;}
