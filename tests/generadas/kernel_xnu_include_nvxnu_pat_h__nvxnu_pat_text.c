// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvxnu_pat_text (kernel/xnu/include/nvxnu_pat.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/xnu/include/nvxnu_pat.h"

int main(void){
 char b[300];struct nvxnu_pat_verdict v={1,1,7,"T","W"};
 int r=nvxnu_pat_text(b,sizeof b,0x12,0x34,1,&v);
 const char*e="0x0000000000000034 (found 0x0000000000000012; entry 6 WC, entry 2 UC-; T): W";
 assert(!strcmp(b,e)&&r==(int)strlen(e));
 nvxnu_pat_text(b,sizeof b,~0ull,0,0,&v);assert(!strcmp(b,"0x0000000000000000 (found 0xffffffffffffffff; entry 6 -, entry 2 -; T): W"));
 assert(nvxnu_pat_text(b,5,0x12,0x34,1,&v)==(int)strlen(e)&&!strcmp(b,"0x00"));
 return 0;}
