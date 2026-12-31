// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvgau_status_name (kernel/audio/src/nvgau_core.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/audio/src/nvgau_core.c"

int main(void){
 assert(!strcmp(nvgau_status_name(NVGAU_OK),"ok"));
 assert(!strcmp(nvgau_status_name(NVGAU_ERR_ARGS),"bad arguments"));
 assert(!strcmp(nvgau_status_name(NVGAU_ERR_EDID),"malformed EDID"));
 assert(!strcmp(nvgau_status_name(NVGAU_NO_AUDIO),"sink takes no audio"));
 assert(!strcmp(nvgau_status_name((enum nvgau_status)99),"?"));
}
