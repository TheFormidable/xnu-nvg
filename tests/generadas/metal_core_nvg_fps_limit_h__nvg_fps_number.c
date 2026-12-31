// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_fps_number (metal/core/nvg_fps_limit.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/core/nvg_fps_limit.h"

#define T(s,v) assert(nvg_fps_number(s,strlen(s))==v)
int main(void){ T("0",0); T("10",10); T("9",-1); T("11",11); T("1000",1000); T("1001",-1); T("60",60); T("000060",60); T("0000060",-1); T("",-1);
 T("6a",-1); T("a6",-1); T("-10",-1); T("1/",-1); T("1:",-1); T("000000",0); assert(nvg_fps_number(NULL,2)==-1); assert(nvg_fps_number("60",0)==-1); assert(nvg_fps_number("605",2)==60); }
