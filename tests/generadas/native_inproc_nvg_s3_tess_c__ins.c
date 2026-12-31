// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de ins (native/inproc/nvg_s3_tess.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/inproc/nvg_s3_tess.c"

int main(void){
 static uint32_t buf[SECW+4]; struct ctx c; memset(&c,0,sizeof c); c.sec[1]=buf;
 uint32_t o[3]={7,8,9}; ins(&c,1,61,3,o);
 assert(c.n[1]==4 && buf[0]==((4u<<16)|61) && buf[1]==7 && buf[2]==8 && buf[3]==9 && !buf[4] && !c.bad);
 ins(&c,1,253,0,NULL); assert(c.n[1]==5 && buf[4]==((1u<<16)|253));
 c.n[1]=SECW-1; ins(&c,1,5,1,o); assert(c.bad && c.n[1]==SECW && !buf[SECW]);
 return 0;}
