// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvga_po_valid_bit (kernel/accel/kext/nvga_cache_model.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/accel/kext/nvga_cache_model.h"

int main(void){ assert(nvga_po_valid_bit(0,0)==1); assert(nvga_po_valid_bit(4,0)==4); assert(nvga_po_valid_bit(0,8)==8); assert(nvga_po_valid_bit(2,2)==2);
 assert(nvga_po_valid_bit(1,2)==0); assert(nvga_po_valid_bit(6,0)==0); assert(nvga_po_valid_bit(0x8000,0)==0x8000); return 0;}
