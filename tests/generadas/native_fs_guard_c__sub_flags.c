// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de sub_flags (native/fs_guard.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/fs_guard.c"

#include <assert.h>
static void t(uint64_t a,uint64_t b,uint64_t w){uint64_t g=sub_flags(0x202,a,b,a-b);assert(g==(0x202|w));assert(sub_flags(0xad7,a,b,a-b)==(0x202|w));}
int main(void){
 t(5,5,0x44);t(0,1,0x1|0x10|0x80|0x4);t(2,1,0);t(0x10,1,0x10|0x4);
 t(0x8000000000000000ull,1,0x800|0x10|0x4);t(0x7fffffffffffffffull,~0ull,0x800|0x1|0x80|0x4);
 t(1,2,0x1|0x10|0x80|0x4);t(~0ull,1,0x80);t(0x20,0x10,0x0);return 0;}
