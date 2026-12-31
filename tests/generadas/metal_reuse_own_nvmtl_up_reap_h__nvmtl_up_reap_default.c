// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvmtl_up_reap_default (metal/reuse-own/nvmtl_up_reap.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/reuse-own/nvmtl_up_reap.h"

#include <assert.h>
int main(void){
 assert(nvmtl_up_reap_default(0,0)==1); assert(nvmtl_up_reap_default("1","app")==1); assert(nvmtl_up_reap_default("",0)==1);
 assert(nvmtl_up_reap_default("0","app")==0); assert(nvmtl_up_reap_default("0x",0)==0);
 assert(nvmtl_up_reap_default(0,"WindowServer")==0); assert(nvmtl_up_reap_default("1","WindowServer")==0);
 assert(nvmtl_up_reap_default(0,"WindowServer2")==1);
 return 0;}
