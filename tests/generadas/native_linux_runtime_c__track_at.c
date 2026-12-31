// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de track_at (native/linux_runtime.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/linux_runtime.c"

int main(void){
    uint64_t a[3],b[3];void*q=malloc(300);nvg_guest_heap_mark(1);nvg_guest_heap_stats(a);
    assert(track_at(q,42)==q);nvg_guest_heap_stats(b);
    assert(b[0]==a[0]+1&&b[1]==a[1]+malloc_size(q)&&b[2]==a[2]+1);
    uintptr_t pc[2];size_t s[2];assert(nvg_guest_heap_sites(pc,s,NULL,2)==1&&pc[0]==42);
    assert(track_at(NULL,1)==NULL);nvg_guest_heap_stats(a);assert(a[0]==b[0]&&a[1]==b[1]&&a[2]==b[2]);
    return 0;}
