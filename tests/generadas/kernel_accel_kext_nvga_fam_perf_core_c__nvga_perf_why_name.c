// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvga_perf_why_name (kernel/accel/kext/nvga_fam_perf_core.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/accel/kext/nvga_fam_perf_core.c"

int main(void){ const char*n[]={"ok","rm-error","not-executed","out-of-range","no-gpu-sensor","no-sample","bad-ring","same-stamp","mismatch","rm-not-open"};
 for(int i=0;i<10;i++) assert(!strcmp(nvga_perf_why_name(i),n[i])); assert(!strcmp(nvga_perf_why_name(10),"?")); assert(!strcmp(nvga_perf_why_name(~0u),"?")); return 0;}
