// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvmtl_fence_thread_has (metal/reuse-own/nvmtl_fence.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/reuse-own/nvmtl_fence.h"

int main(void){nvmtl_fence_thread t={2,{5,6,7}};
 assert(!nvmtl_fence_thread_has(0,5));assert(!nvmtl_fence_thread_has(&t,0));assert(nvmtl_fence_thread_has(&t,5)==1);assert(nvmtl_fence_thread_has(&t,6)==1);assert(!nvmtl_fence_thread_has(&t,7));
 t.sid[0]=0;assert(!nvmtl_fence_thread_has(&t,0));
 struct{nvmtl_fence_thread t;uint32_t x[4];}y={{20,{0}},{99,99,99,99}};y.t.sid[15]=3;assert(nvmtl_fence_thread_has(&y.t,3));assert(!nvmtl_fence_thread_has(&y.t,99));
 return 0;}
