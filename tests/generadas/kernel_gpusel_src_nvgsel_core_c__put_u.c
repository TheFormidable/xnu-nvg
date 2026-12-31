// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de put_u (kernel/gpusel/src/nvgsel_core.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/gpusel/src/nvgsel_core.c"

static void t(unsigned long long v,unsigned base,size_t n,size_t at,const char *exp){
 char b[64]; memset(b,'#',sizeof b); size_t r=put_u(b,n,at,v,base);
 assert(r==at+strlen(exp)); assert(!memcmp(b+at,exp,strlen(exp))); assert(b[r]=='#'); if(at) assert(b[at-1]=='#'); }
int main(void){
 t(0,10,64,0,"0"); t(7,10,64,2,"7"); t(1234,10,64,0,"1234"); t(255,16,64,1,"ff"); t(10,10,64,0,"10");
 t(5,2,64,0,"101"); t(1234,10,4,0,"123"); t(1234,10,5,0,"1234"); t(1234,10,3,1,"1"); t(5,10,1,0,""); t(5,10,0,0,"");
 t(0x89abcdefUL,16,64,0,"89abcdef");
 t(0xffffffUL,2,64,0,"111111111111111111111111");
 t(0x1ffffffUL,2,64,0,"111111111111111111111111");
}
