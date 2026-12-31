// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvga_po_absorb_own (kernel/accel/kext/nvga_cache_model.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/accel/kext/nvga_cache_model.h"

int main(void){ uint64_t s=0xabcd00000005ull;
 assert(nvga_po_absorb_own(s,0,5,9)==s); assert(nvga_po_absorb_own(s,1,6,9)==s);
 assert(nvga_po_absorb_own(s,1,5,9)==0xabcd00000009ull);
 assert(nvga_po_absorb_own(s,1,0x7700000005ull,0x99000000ffull)==0xabcd000000ffull); return 0;}
