// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvmtl_free_offmain_ok (metal/reuse-own/nvmtl_ws_capture.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/reuse-own/nvmtl_ws_capture.h"

#define F nvmtl_free_offmain_ok
int main(void){ assert(F(1,1,0,0,0,0,0,10,100)==1); assert(F(0,1,0,0,0,0,0,10,100)==0); assert(F(1,0,0,0,0,0,0,10,100)==0);
 assert(F(1,1,1,0,0,0,0,10,100)==0); assert(F(1,1,0,1,0,0,0,10,100)==0); assert(F(1,1,0,0,1,0,0,10,100)==0); assert(F(1,1,0,0,0,1,0,10,100)==0);
 assert(F(1,1,0,0,0,0,0,100,100)==1); assert(F(1,1,0,0,0,0,0,101,100)==-1); assert(F(1,1,0,0,0,0,90,10,100)==1); assert(F(1,1,0,0,0,0,91,10,100)==-1);
 assert(F(1,1,0,0,0,0,100,1,100)==-1); assert(F(1,1,0,0,0,0,UINT64_MAX,10,100)==-1); assert(F(0,1,0,0,0,0,0,101,100)==0); return 0; }
