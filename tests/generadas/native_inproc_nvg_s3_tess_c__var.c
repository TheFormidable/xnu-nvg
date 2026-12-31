// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de var (native/inproc/nvg_s3_tess.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/inproc/nvg_s3_tess.c"

int main(void){
 struct ctx c; init(&c);
 uint32_t v=var(&c,3,50,0); assert(v==1 && c.ni==0);
 uint32_t w[]={4u<<16|32,2,3,50, 4u<<16|59,2,1,3};
 assert(c.n[S_TYPES]==8 && !memcmp(w,c.sec[S_TYPES],sizeof w));
 uint32_t v2=var(&c,1,50,1); assert(c.ni==1 && c.iface[0]==v2 && !c.bad);
 unsigned cap=sizeof c.iface/sizeof c.iface[0];
 while(c.ni<cap) var(&c,1,50,1);
 assert(!c.bad && c.iface[cap-1]);
 var(&c,1,50,1); assert(c.bad && c.ni==cap);
 return 0;}
