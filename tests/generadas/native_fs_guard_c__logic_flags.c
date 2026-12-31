// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de logic_flags (native/fs_guard.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/fs_guard.c"

#include <assert.h>
int main(void){
 assert(logic_flags(0,0)==0x44);assert(logic_flags(~0ull,0)==((~0ull&~0x8d5ull)|0x44));
 assert(logic_flags(0x8d5,1)==0);assert(logic_flags(0x202,1)==0x202);
 assert(logic_flags(0,3)==4);assert(logic_flags(0,1ull<<63)==0x84);assert(logic_flags(0,0x100)==4);
 assert(logic_flags(0,~0ull)==0x84);assert(logic_flags(0,1ull<<62)==4);assert(logic_flags(0,0x80)==0);return 0;}
