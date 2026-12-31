// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvmtl_fence_hold_reset (metal/reuse-own/nvmtl_fence.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/reuse-own/nvmtl_fence.h"

int main(void){nvmtl_fence_hold h;memset(&h,0xFF,sizeof h);nvmtl_fence_hold_reset(&h);assert(!h.cookie&&!h.n&&!h.overflow);for(int i=0;i<16;i++)assert(!h.sid[i]&&!h.last[i]&&!h.planes[i]);return 0;}
