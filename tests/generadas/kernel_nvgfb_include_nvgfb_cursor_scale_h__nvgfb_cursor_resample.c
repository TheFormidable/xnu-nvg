// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvgfb_cursor_resample (kernel/nvgfb/include/nvgfb_cursor_scale.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/nvgfb/include/nvgfb_cursor_scale.h"

int main(void){
 static unsigned s[257*4], d[257*4];
 unsigned a=0xff102030u;
 for(int i=0;i<1028;i++){s[i]=a;d[i]=7;}
 assert(!nvgfb_cursor_resample(NULL,1,1,s,1,1)); assert(!nvgfb_cursor_resample(d,1,1,NULL,1,1));
 assert(!nvgfb_cursor_resample(d,0,1,s,1,1)); assert(!nvgfb_cursor_resample(d,1,0,s,1,1));
 assert(!nvgfb_cursor_resample(d,1,1,s,0,1)); assert(!nvgfb_cursor_resample(d,1,1,s,1,0));
 assert(!nvgfb_cursor_resample(d,257,1,s,1,1)); assert(!nvgfb_cursor_resample(d,1,257,s,1,1));
 assert(!nvgfb_cursor_resample(d,1,1,s,257,1)); assert(!nvgfb_cursor_resample(d,1,1,s,1,257)); assert(d[0]==7);
 assert(nvgfb_cursor_resample(d,256,1,s,1,1)&&d[0]==a&&d[255]==a&&d[256]==7);
 assert(nvgfb_cursor_resample(d,1,256,s,1,1)&&d[255]==a);
 assert(nvgfb_cursor_resample(d,1,1,s,256,1)&&d[0]==a);
 assert(nvgfb_cursor_resample(d,1,1,s,1,256)&&d[0]==a);
 /* copia e indices de fila */
 unsigned q[6]={0xff000001u,0xff000002u,0xff000003u,0xff000004u,0xff000005u,0xff000006u},o[13];
 o[6]=99; assert(nvgfb_cursor_resample(o,3,2,q,3,2)); assert(!memcmp(o,q,sizeof q)&&o[6]==99);
 o[12]=99; assert(nvgfb_cursor_resample(o,6,2,q,3,2)); assert(o[0]==q[0]&&o[1]==q[0]&&o[5]==q[2]&&o[6]==q[3]&&o[11]==q[5]&&o[12]==99);
 return 0;}
