// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvmtl_zero_bytes_ (metal/reuse-own/nvmtl_zero_scan.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/reuse-own/nvmtl_zero_scan.h"

int main(void){ unsigned char b[40]={0}; assert(nvmtl_zero_bytes_(b,0)==1); assert(nvmtl_zero_bytes_(b,40)==1);
 for(int i=0;i<32;i++){ for(int v=0;v<8;v++){ b[i]=1<<v; assert(!nvmtl_zero_bytes_(b,32)); assert(nvmtl_zero_bytes_(b,i)==1); assert(!nvmtl_zero_bytes_(b,i+1)); } b[i]=0; }
 b[32]=1; assert(nvmtl_zero_bytes_(b,32)==1); b[0]=0x80; b[1]=0x80; assert(!nvmtl_zero_bytes_(b,2)); return 0; }
