// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_malloc_at (native/linux_runtime.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/linux_runtime.c"

#include <malloc/malloc.h>
#include <errno.h>
static size_t asked=12345;
void*malloc(size_t n){asked=n;void*p=malloc_zone_malloc(malloc_default_zone(),n);if(!p)errno=ENOMEM;return p;}
int main(void){
    int*e=nvg_errno_location();*e=0;
    char*q=nvg_malloc_at(100,5);assert(q&&*e==0&&asked==100);memset(q,1,100);
    assert(nvg_malloc_at(0,5)&&*e==0&&asked==1);
    *e=0;asked=12345;assert(!nvg_malloc_at((size_t)PTRDIFF_MAX+1,0)&&*e==12&&asked==12345);
    *e=0;assert(!nvg_malloc_at(SIZE_MAX,0)&&*e==12&&asked==12345);
    *e=0;assert(!nvg_malloc_at((size_t)PTRDIFF_MAX,0)&&*e==12&&asked==(size_t)PTRDIFF_MAX);
    return 0;}
