// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvmtl_argbuf_handle_elements (metal/reuse-own/nvmtl_argbuf_elems.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/reuse-own/nvmtl_argbuf_elems.h"

static void t(long c,long s,long l,unsigned n,unsigned st){unsigned x=77;assert(nvmtl_argbuf_handle_elements(c,s,l,&x)==n);assert(x==st);}
int main(void){
 t(8,8,1,8,8);t(8,64,1,8,8);t(0,64,8,8,8);t(1,64,8,8,8);t(2,16,3,1,0);t(2,48,3,6,8);t(2,24,3,6,8);
 t(-1,64,8,1,0);t(0,0,8,1,0);t(0,-8,8,1,0);t(0,64,0,1,0);t(0,8,1,1,0);t(1,8,1,1,0);t(2,8,1,2,8);t(0,16,2,2,8);
 t(8,32,1,1,0);t(0,32,8,1,0);t(0,8,8,1,0);t(1,8,8,1,0);
 t(4096,8,1,4096,8);t(4097,8,1,1,0);t(0,32768,4096,4096,8);t(0,32776,4097,1,0);t(64,8*64,64,4096,8);t(64,8*65,65,1,0);
 return 0;}
