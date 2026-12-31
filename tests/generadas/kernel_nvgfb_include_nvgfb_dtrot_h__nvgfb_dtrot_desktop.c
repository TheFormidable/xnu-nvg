// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvgfb_dtrot_desktop (kernel/nvgfb/include/nvgfb_dtrot.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/nvgfb/include/nvgfb_dtrot.h"

int main(void){
 uint32_t w=0,h=0;
 nvgfb_dtrot_desktop(10,20,0,&w,&h);assert(w==10&&h==20);
 nvgfb_dtrot_desktop(10,20,0x10,&w,&h);assert(w==20&&h==10);
 nvgfb_dtrot_desktop(10,20,0x60,&w,&h);assert(w==10&&h==20);
 nvgfb_dtrot_desktop(10,20,0x71,&w,&h);assert(w==20&&h==10);
 w=1;nvgfb_dtrot_desktop(10,20,0x10,&w,NULL);assert(w==20);
 h=1;nvgfb_dtrot_desktop(10,20,0x10,NULL,&h);assert(h==10);
 return 0;}
