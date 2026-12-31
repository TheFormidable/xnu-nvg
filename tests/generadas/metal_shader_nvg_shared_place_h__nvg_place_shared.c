// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_place_shared (metal/shader/nvg_shared_place.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/shader/nvg_shared_place.h"

static uint32_t r[66*8];
static void arr(int i,uint32_t size,uint32_t el){ uint32_t *a=r+66*i,*e=a+66; a[1]=2; a[2]=0x20000; e[2]=0x20000; a[22]=size; e[22]=el; }
int main(void){ assert(nvg_place_shared(r,0)==0); assert(nvg_place_shared(r,1)==0);
 arr(0,20,1); arr(2,32,2); arr(4,5,4); arr(6,16,0); for(int i=0;i<8;i++){ r[66*i+29]=777; r[66*i+31]=4; }
 assert(nvg_place_shared(r,8)==96); assert(r[66+29]==0&&r[66*3+29]==32&&r[66*5+29]==64&&r[66*7+29]==80);
 assert(r[31]==1&&r[66*2+31]==2&&r[66*4+31]==4&&r[66*6+31]==4); assert(r[29]==777&&r[66*2+29]==777);
 memset(r,0,sizeof r); arr(0,16,3); r[31]=4; assert(nvg_place_shared(r,2)==16 && r[31]==3);
 memset(r,0,sizeof r); arr(0,16,1); r[1]=1; assert(!nvg_place_shared(r,2));
 memset(r,0,sizeof r); arr(0,16,1); r[2]=0x10000; assert(!nvg_place_shared(r,2));
 memset(r,0,sizeof r); arr(0,16,1); r[68]=0x10000; assert(!nvg_place_shared(r,2));
 memset(r,0,sizeof r); arr(0,16,1); r[2]=0xfffe0000u; r[68]=0x60000; assert(nvg_place_shared(r,2)==16);
 memset(r,0,sizeof r); arr(0,16,1); assert(!nvg_place_shared(r,1));
 /* el elemento emparejado no se reexamina */
 memset(r,0,sizeof r); arr(0,16,1); arr(1,100,1); assert(nvg_place_shared(r,3)==16); return 0; }
