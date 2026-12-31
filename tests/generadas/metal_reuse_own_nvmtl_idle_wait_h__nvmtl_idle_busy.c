// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvmtl_idle_busy (metal/reuse-own/nvmtl_idle_wait.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/reuse-own/nvmtl_idle_wait.h"

int main(void){ int v=0; assert(!nvmtl_idle_busy(&v,0)); assert(!nvmtl_idle_busy(&v,1));
 v=1; assert(nvmtl_idle_busy(&v,0)==1); assert(nvmtl_idle_busy(&v,1)==1);
 v=-1; assert(nvmtl_idle_busy(&v,0)==1); assert(nvmtl_idle_busy(&v,1)==0); return 0; }
