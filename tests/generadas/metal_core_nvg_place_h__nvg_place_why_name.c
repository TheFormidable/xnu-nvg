// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_place_why_name (metal/core/nvg_place.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/core/nvg_place.h"

int main(void){
#define T(w,s) assert(!strcmp(nvg_place_why_name(NVG_PLACE_##w),s))
 T(SYS_GATE,"soft VRAM gate");T(SYS_REFUSED,"VRAM refused it");T(SYS_BIND,"its bind was refused");T(VRAM_BIND,"its bind in system memory was refused");T(VRAM,"");T(HOST,"");
 assert(!*nvg_place_why_name((enum nvg_place_why)99)); }
