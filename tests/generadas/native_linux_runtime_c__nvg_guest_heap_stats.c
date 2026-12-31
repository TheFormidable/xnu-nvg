// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_guest_heap_stats (native/linux_runtime.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/linux_runtime.c"

int main(void){ uint64_t o[4]={9,9,9,77}; guest_live_blocks=11; guest_live_bytes=22; guest_alloc_calls=33;
 nvg_guest_heap_stats(o); assert(o[0]==11&&o[1]==22&&o[2]==33&&o[3]==77); return 0;}
