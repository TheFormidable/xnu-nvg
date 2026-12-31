// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvgsel_why_name (kernel/gpusel/src/nvgsel_core.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/gpusel/src/nvgsel_core.c"

int main(void){
#define T(w,s) assert(!strcmp(nvgsel_why_name(NVGSEL_WHY_##w),s))
 T(NONE,"none");T(FORCED,"forced");T(KEPT,"kept");T(BOOT_DISPLAY,"boot-display");T(MOST_HEADS,"most-heads");
 T(DISCRETE,"discrete");T(LOWEST_LOC,"lowest-location");T(RECOVERY,"recovery");T(ONLY,"only");
 assert(!strcmp(nvgsel_why_name((enum nvgsel_why)99),"?"));
}
