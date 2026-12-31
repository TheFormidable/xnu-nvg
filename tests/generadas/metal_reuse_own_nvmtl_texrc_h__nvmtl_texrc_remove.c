// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvmtl_texrc_remove (metal/reuse-own/nvmtl_texrc.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/reuse-own/nvmtl_texrc.h"

#include <assert.h>
static nvmtl_texrc_state s;
static void init(int n){ memset(&s,0,sizeof s); s.n=n; for(int i=0;i<n;i++){s.e[i].bytes=1u<<(i%20); s.e[i].parked_ns=100+i; s.bytes+=s.e[i].bytes;} }
int main(void){
 init(4); nvmtl_texrc_remove(&s,1);
 assert(s.n==3 && s.bytes==1+4+8); assert(s.e[0].parked_ns==100&&s.e[1].parked_ns==102&&s.e[2].parked_ns==103);
 init(4); nvmtl_texrc_remove(&s,0); assert(s.n==3&&s.bytes==14&&s.e[0].parked_ns==101&&s.e[2].parked_ns==103);
 init(4); nvmtl_texrc_remove(&s,3); assert(s.n==3&&s.bytes==7&&s.e[2].parked_ns==102);
 init(NVMTL_TEXRC_N); s.reused=55; nvmtl_texrc_remove(&s,0); assert(s.n==NVMTL_TEXRC_N-1&&s.e[30].parked_ns==131&&s.reused==55);
 init(1); nvmtl_texrc_remove(&s,0); assert(s.n==0&&s.bytes==0);
 return 0;}
