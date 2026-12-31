// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvggl_extra_find (gl/gld/nvggl/nvggl_extra.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "gl/gld/nvggl/nvggl_extra.h"

int main(void){
 static struct nvggl_extra x; x.n=2; x.name[0]="a"; x.name[1]="bb"; x.name[2]="c";
 assert(nvggl_extra_find(&x,"a")==0); assert(nvggl_extra_find(&x,"bb")==1);
 assert(nvggl_extra_find(&x,"c")==-1); assert(nvggl_extra_find(&x,"b")==-1);
 x.n=0; assert(nvggl_extra_find(&x,"a")==-1);
 return 0;}
