// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_posix_memalign (native/linux_runtime.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/linux_runtime.c"

int main(void){ void*p=(void*)7; uint64_t s[3];
 assert(nvg_posix_memalign(NULL,16,8)==22); assert(nvg_posix_memalign(&p,0,8)==22); assert(nvg_posix_memalign(&p,4,8)==22); assert(nvg_posix_memalign(&p,24,8)==22);
 assert(nvg_posix_memalign(&p,16,(size_t)PTRDIFF_MAX+1)==12); assert(p==(void*)7);
 assert(nvg_posix_memalign(&p,16,PTRDIFF_MAX)==12); assert(p==(void*)7);
 assert(nvg_posix_memalign(&p,8,8)==0 && p!=(void*)7); assert(nvg_posix_memalign(&p,4096,100)==0 && !((uintptr_t)p%4096) && malloc_size(p)>=100);
 assert(nvg_posix_memalign(&p,64,0)==0 && p && malloc_size(p)<=64);
 nvg_guest_heap_stats(s); assert(s[0]==3&&s[2]==3);
 return 0;}
