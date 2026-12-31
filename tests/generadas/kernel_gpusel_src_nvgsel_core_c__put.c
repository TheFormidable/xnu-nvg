// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de put (kernel/gpusel/src/nvgsel_core.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/gpusel/src/nvgsel_core.c"

int main(void){
 char b[16]; memset(b,'#',16);
 assert(put(b,16,0,"abc")==3); assert(!memcmp(b,"abc#",4));
 assert(put(b,16,3,"de")==5); assert(!memcmp(b,"abcde#",6));
 assert(put(b,16,0,"")==0&&b[0]=='a');
 memset(b,'#',16); assert(put(b,4,0,"abcdef")==3); assert(!memcmp(b,"abc#",4));
 assert(put(b,1,0,"z")==0&&b[0]=='a'); assert(put(b,0,0,"z")==0);
 memset(b,'#',16); assert(put(b,4,3,"z")==3&&b[3]=='#'); assert(put(b,4,2,"z")==3&&b[2]=='z');
 return 0;}
