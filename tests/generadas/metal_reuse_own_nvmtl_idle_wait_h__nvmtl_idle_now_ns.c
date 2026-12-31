// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvmtl_idle_now_ns (metal/reuse-own/nvmtl_idle_wait.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/reuse-own/nvmtl_idle_wait.h"

int main(void){ struct timespec a,b; clock_gettime(CLOCK_MONOTONIC,&a); uint64_t x=nvmtl_idle_now_ns(); clock_gettime(CLOCK_MONOTONIC,&b);
 uint64_t lo=a.tv_sec*1000000000ull+a.tv_nsec, hi=b.tv_sec*1000000000ull+b.tv_nsec; assert(x>=lo && x<=hi); return 0; }
