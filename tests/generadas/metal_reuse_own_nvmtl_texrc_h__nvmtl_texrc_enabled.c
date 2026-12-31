// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvmtl_texrc_enabled (metal/reuse-own/nvmtl_texrc.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/reuse-own/nvmtl_texrc.h"

int main(void){ assert(nvmtl_texrc_enabled(0,0)==1); assert(nvmtl_texrc_enabled("1","App")==1); assert(!nvmtl_texrc_enabled("0","App"));
 assert(!nvmtl_texrc_enabled("01",0)); assert(nvmtl_texrc_enabled("",0)==1); assert(!nvmtl_texrc_enabled(0,"WindowServer"));
 assert(!nvmtl_texrc_enabled("1","WindowServer")); assert(nvmtl_texrc_enabled(0,"WindowServerX")==1); return 0; }
