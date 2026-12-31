// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de tid (native/inproc/nvg_s3_tess.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/inproc/nvg_s3_tess.c"

int main(void){
 struct ctx c; init(&c);
 unsigned codes[]={OpTypeVoid,OpTypeBool,OpTypeFloat,OpTypeInt,OpTypeVector,OpTypeArray,OpTypePointer,OpTypeRuntimeArray,OpTypeFunction,OpConstant};
 uint32_t ids[10];
 for(int i=0;i<10;i++){ids[i]=tid(&c,codes[i],32,5); assert(ids[i]==(uint32_t)i+1);}
 size_t n=c.n[S_TYPES];
 for(int i=0;i<10;i++) assert(tid(&c,codes[i],32,5)==ids[i]);
 assert(c.n[S_TYPES]==n && c.ncache==10 && !c.bad);
 uint32_t w[]={2u<<16|19,1, 2u<<16|20,2, 3u<<16|22,3,32, 4u<<16|21,4,32,5, 4u<<16|23,5,32,5, 4u<<16|28,6,32,5, 4u<<16|32,7,32,5,
   3u<<16|29,8,32, 3u<<16|33,9,32, 4u<<16|43,32,10,5};
 assert(n==sizeof w/4 && !memcmp(w,c.sec[S_TYPES],sizeof w));
 /* la clave son los tres */
 assert(tid(&c,OpTypeInt,32,6)!=ids[3]); assert(tid(&c,OpTypeInt,33,5)!=ids[3]);
 while(c.ncache<MAX_CACHE) assert(tid(&c,OpTypeFloat,1000+c.ncache,0));
 assert(!c.bad); assert(tid(&c,OpTypeFloat,32,5)==3 && !c.bad);
 assert(tid(&c,OpTypeFloat,99999,0)==0 && c.bad && c.ncache==MAX_CACHE);
 return 0;}
