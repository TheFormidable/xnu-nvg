// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de hexv (kernel/gpusel/src/nvgsel_core.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/gpusel/src/nvgsel_core.c"

int main(void){ for(int i=-128;i<128;i++){ char c=(char)i; int e=-1; const char *s="0123456789abcdef",*u="0123456789ABCDEF";
 for(int k=0;k<16;k++) if(c==s[k]||c==u[k]) e=k; assert(hexv(c)==e); } }
