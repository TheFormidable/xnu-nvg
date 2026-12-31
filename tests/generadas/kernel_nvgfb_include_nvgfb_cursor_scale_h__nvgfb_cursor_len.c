// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvgfb_cursor_len (kernel/nvgfb/include/nvgfb_cursor_scale.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/nvgfb/include/nvgfb_cursor_scale.h"

int main(void){
 assert(nvgfb_cursor_len(0,100,50)==0); assert(nvgfb_cursor_len(32,0,50)==32); assert(nvgfb_cursor_len(32,50,0)==32);
 assert(nvgfb_cursor_len(32,77,77)==32); assert(nvgfb_cursor_len(32,200,100)==64); assert(nvgfb_cursor_len(32,100,200)==16);
 assert(nvgfb_cursor_len(3,1,2)==2); assert(nvgfb_cursor_len(5,1,4)==1); assert(nvgfb_cursor_len(7,1,4)==2); assert(nvgfb_cursor_len(4,2,3)==3);
 assert(nvgfb_cursor_len(1,1,1000)==1);
 assert(nvgfb_cursor_len(0xffffffffu,2,1)==0xffffffffu); assert(nvgfb_cursor_len(0x80000000u,2,1)==0xffffffffu);
 assert(nvgfb_cursor_len(0xfffffffeu,3,3+1)!=0xffffffffu); assert(nvgfb_cursor_len(0xffffffffu,100000,100001)<0xffffffffu);
 assert(nvgfb_cursor_len(100000,100000,2)==0xffffffffu);
 return 0;}
