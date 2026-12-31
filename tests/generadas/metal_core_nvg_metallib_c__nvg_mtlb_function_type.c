// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_mtlb_function_type (metal/core/nvg_metallib.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/core/nvg_metallib.c"

#include <assert.h>
int main(void){uint32_t e[]={1,2,3,0,5,0,6,7,8,0};
 for(int i=0;i<10;i++)assert(nvg_mtlb_function_type(i)==e[i]);
 assert(nvg_mtlb_function_type(1000)==0);return 0;}
