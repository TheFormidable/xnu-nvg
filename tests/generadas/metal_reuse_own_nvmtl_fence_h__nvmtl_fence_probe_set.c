// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvmtl_fence_probe_set (metal/reuse-own/nvmtl_fence.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/reuse-own/nvmtl_fence.h"

int main(void){nvmtl_fence_state s={0,0,0};
 assert(nvmtl_fence_probe_set(&s,10,0,1,1)==1&&s.active==1&&s.accel==1&&s.next_probe_ns==10+1000000000ull);
 assert(nvmtl_fence_probe_set(&s,20,0,5,7)==0&&s.active==1&&s.accel==1&&s.next_probe_ns==20+1000000000ull);
 assert(nvmtl_fence_probe_set(&s,0,0,1,0)==1&&s.active&&!s.accel);
 assert(nvmtl_fence_probe_set(&s,0,0,1,1)==1&&s.accel);
 assert(nvmtl_fence_probe_set(&s,0,NVMTL_FENCE_ST_OFF,1,1)==1&&!s.active&&!s.accel);
 assert(nvmtl_fence_probe_set(&s,0,0,0,1)==0&&!s.active&&!s.accel);
 assert(nvmtl_fence_probe_set(&s,0,1,1,1)==0&&!s.active);
 s.active=1;assert(nvmtl_fence_probe_set(&s,0,0,0,0)==1&&!s.active);
 return 0;}
