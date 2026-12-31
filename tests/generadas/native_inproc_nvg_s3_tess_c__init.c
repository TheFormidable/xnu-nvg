// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de init (native/inproc/nvg_s3_tess.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/inproc/nvg_s3_tess.c"

int main(void){
 struct ctx c; memset(&c,0xAA,sizeof c); init(&c);
 assert(c.id==1 && !c.bad && !c.ncache && !c.ni);
 for(int i=0;i<S_COUNT;i++){assert(c.sec[i] && !c.n[i]); memset(c.sec[i],1,SECW*sizeof(uint32_t));}
 for(int i=0;i<S_COUNT;i++)for(int j=0;j<i;j++)assert(c.sec[i]!=c.sec[j]);
 done(&c); return 0;}
