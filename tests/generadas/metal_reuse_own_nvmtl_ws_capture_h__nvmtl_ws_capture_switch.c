// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvmtl_ws_capture_switch (metal/reuse-own/nvmtl_ws_capture.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/reuse-own/nvmtl_ws_capture.h"

int main(void){ const char *w="WindowServer"; assert(nvmtl_ws_capture_switch(0,w)==1); assert(nvmtl_ws_capture_switch("1",w)==1); assert(nvmtl_ws_capture_switch("",w)==1);
 assert(!nvmtl_ws_capture_switch("0",w)); assert(!nvmtl_ws_capture_switch("0x",w)); assert(!nvmtl_ws_capture_switch(0,0)); assert(!nvmtl_ws_capture_switch("1","app")); assert(!nvmtl_ws_capture_switch(0,"WindowServerX")); return 0; }
