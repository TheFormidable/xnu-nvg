// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvggl_extra_add (gl/gld/nvggl/nvggl_extra.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "gl/gld/nvggl/nvggl_extra.h"

int main(void){
 static struct nvggl_extra x; char b[32];
 assert(nvggl_extra_add(&x,"glA")==0); assert(nvggl_extra_add(&x,"glB")==1);
 assert(nvggl_extra_add(&x,"glA")==0); assert(x.n==2);
 assert(nvggl_extra_add(&x,"glB")==1); assert(x.n==2);
 assert(nvggl_extra_add(&x,"glWin32X")==-1); assert(x.n==2);
 for(int i=2;i<NVGGL_EXTRA_MAX;i++){ sprintf(b,"f%d",i); assert(nvggl_extra_add(&x,b)==i); }
 assert(nvggl_extra_add(&x,"extra")==-1); assert(x.n==NVGGL_EXTRA_MAX);
 assert(nvggl_extra_add(&x,"glB")==1);
 return 0;}
