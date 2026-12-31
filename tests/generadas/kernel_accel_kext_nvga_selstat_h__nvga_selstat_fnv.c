// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvga_selstat_fnv (kernel/accel/kext/nvga_selstat.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/accel/kext/nvga_selstat.h"

int main(void){
 assert(nvga_selstat_fnv("")==2166136261u);
 assert(nvga_selstat_fnv("a")==0xe40c292cu);
 assert(nvga_selstat_fnv("foobar")==0xbf9cf968u);
 assert(nvga_selstat_fnv("abcdefghijklmnopqrst")==nvga_selstat_fnv("abcdefghijklmnopqrstXYZ"));
 assert(nvga_selstat_fnv("abcdefghijklmnopqrs")!=nvga_selstat_fnv("abcdefghijklmnopqrst"));
 return 0;}
