// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvgfb_probe_options (kernel/nvgfb/include/nvgfb_dtrot.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/nvgfb/include/nvgfb_dtrot.h"

int main(void){
 assert(nvgfb_probe_options(0)==0);
 assert(nvgfb_probe_options(0x00050000u)==0x00050000u); /* sin 0x400 */
 assert(nvgfb_probe_options(0x00100400u)==0x00100400u); /* sin nibble bajo */
 assert(nvgfb_probe_options(0x00010400u)==0x00100400u);
 assert(nvgfb_probe_options(0x00070400u)==0x00700400u);
 assert(nvgfb_probe_options(0x12350400u)==0x12500400u);
 assert(nvgfb_probe_options(0x000fabcdu|0x400u)==(0x00f00000u|((0x000fabcdu|0x400u)&0xffffu)));
 assert(nvgfb_probe_options(0x00030401u)==0x00300401u);
 return 0;}
