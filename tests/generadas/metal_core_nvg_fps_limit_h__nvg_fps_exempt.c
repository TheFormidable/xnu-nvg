// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_fps_exempt (metal/core/nvg_fps_limit.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/core/nvg_fps_limit.h"

int main(void){ const char *s[]={"WindowServer","loginwindow","Dock","SystemUIServer","ControlCenter","launchd"};
 for(int i=0;i<6;i++) assert(nvg_fps_exempt(s[i])==1); assert(nvg_fps_exempt(0)==1); assert(nvg_fps_exempt("")==1);
 assert(nvg_fps_exempt("Game")==0); assert(nvg_fps_exempt("Doc")==0); assert(nvg_fps_exempt("Docks")==0); }
