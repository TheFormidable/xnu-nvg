// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de hz_add_image_barrier (metal/core/nvg_exec.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/core/nvg_exec.c"

static struct nvg_hz_image_barrier a[3]; static struct nvg_hz_barriers o;
static struct nvg_hz_image_barrier B(uint32_t mip,uint32_t lay){ struct nvg_hz_image_barrier b={9,mip,1,lay,1,1,2,3,4,5,6}; return b; }
static void add(uint32_t m,uint32_t l){ struct nvg_hz_image_barrier b=B(m,l); hz_add_image_barrier(&o,&b); }
static void rs(size_t cap){ memset(a,0,sizeof a); o.image=a; o.image_cap=cap; o.image_needed=o.image_count=0; }
int main(void){
 rs(3); add(0,0); add(0,1); add(0,2); assert(o.image_needed==1 && a[0].layer_count==3);
 add(1,3); assert(o.image_needed==2); add(1,5); assert(o.image_needed==3 && a[1].layer_count==1); add(1,6); assert(o.image_needed==3 && a[2].layer_count==2);
 rs(3); add(0,0); struct nvg_hz_image_barrier b=B(0,1); b.rid=10; hz_add_image_barrier(&o,&b); assert(o.image_needed==2);
 rs(3); add(0,0); a[0].mip_count=2; add(0,1); assert(o.image_needed==2);
 rs(1); add(0,0); add(1,0); assert(o.image_needed==2 && a[1].rid==0); add(1,1); assert(o.image_needed==3);
 rs(1); add(0,0); add(0,1); assert(o.image_needed==1 && a[0].layer_count==2);
 rs(0); o.image=NULL; add(0,0); add(0,1); assert(o.image_needed==2); }
