// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvga_perf_keys (kernel/accel/kext/nvga_fam_perf_core.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/accel/kext/nvga_fam_perf_core.c"

static struct nvga_perf_state S;
int main(void){ struct nvga_perf_kv o[NVGA_PERF_KEYS]; nvga_perf_init(&S); assert(nvga_perf_keys(&S,5,o)==8);
 for(int k=0;k<8;k++){ assert(!o[k].present && !o[k].value && !strcmp(o[k].key,nvga_perf_key_name(k))); assert(o[k].bits==(k<6?32:64)); assert(!strcmp(o[k].unit,k==0?"C":k<6?"%":"bytes")); }
 S.temp_ok=1; S.temp_c=55; S.util_ok=1; S.util_host_ns=1000; S.gr=149; S.fb=250; S.enc=10000; S.dec=49; S.vram_ok=1; S.vram_used=5ull<<32; S.vram_free=7ull<<33;
 nvga_perf_keys(&S,1000,o); uint64_t e[8]={55,1,1,3,100,0,5ull<<32,7ull<<33}; for(int k=0;k<8;k++) assert(o[k].present==1 && o[k].value==e[k]);
 nvga_perf_keys(&S,1000+NVGA_PERF_UTIL_MAX_AGE_NS,o); assert(o[1].present && o[5].present);
 nvga_perf_keys(&S,1001+NVGA_PERF_UTIL_MAX_AGE_NS,o); for(int k=1;k<6;k++) assert(!o[k].present && !o[k].value); assert(o[0].present && o[6].present);
 nvga_perf_keys(&S,999,o); assert(!o[1].present);
 S.util_ok=0; S.vram_ok=0; nvga_perf_keys(&S,1000,o); assert(!o[1].present && !o[6].present && !o[7].value && !o[6].value); return 0;}
