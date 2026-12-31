// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvgfb_hidpi_wanted (kernel/nvgfb/include/nvgfb_dtrot.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/nvgfb/include/nvgfb_dtrot.h"

int main(void){
 assert(nvgfb_hidpi_wanted(3840,0)==1);assert(nvgfb_hidpi_wanted(5000,9999)==1);
 assert(!nvgfb_hidpi_wanted(3839,0));assert(nvgfb_hidpi_wanted(3839,100));
 assert(!nvgfb_hidpi_wanted(2560,0));assert(nvgfb_hidpi_wanted(2560,433));assert(!nvgfb_hidpi_wanted(2560,434));
 assert(!nvgfb_hidpi_wanted(2559,100));assert(!nvgfb_hidpi_wanted(3000,600));assert(nvgfb_hidpi_wanted(3000,508));assert(!nvgfb_hidpi_wanted(3000,509));
 assert(!nvgfb_hidpi_wanted(2560,0xffffffffu));
 return 0;}
