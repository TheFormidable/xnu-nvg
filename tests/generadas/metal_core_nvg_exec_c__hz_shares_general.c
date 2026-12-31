// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de hz_shares_general (metal/core/nvg_exec.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/core/nvg_exec.c"

int main(void){ uint32_t L[]={0,1,2,3,5,6,7,NVG_LAYOUT_PRESENT_SRC};
 for(int i=0;i<8;i++) for(int j=0;j<8;j++){ uint32_t a=L[i],b=L[j]; int e = a==1||b==1 || (a==5&&(b==2||b==3)) || (b==5&&(a==2||a==3)); assert(hz_shares_general(a,b)==e); } }
