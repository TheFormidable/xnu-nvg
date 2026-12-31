// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_facade_flush (metal/core/nvg_facade_flush.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/core/nvg_facade_flush.h"

static const char *names[4]; static unsigned cnt; static int opens,closes,calls,nolib,nosym,mode_ok; static const char *got,*opened,*sym;
uint32_t _dyld_image_count(void){return cnt;}
const char *_dyld_get_image_name(uint32_t i){assert(i<cnt); return names[i];}
static void fl(const char *w){calls++;got=w;}
void *dlopen(const char *n,int m){opens++;opened=n; mode_ok=(m&RTLD_NOLOAD)!=0; return nolib?0:(void*)0x10;}
void *dlsym(void *h,const char *s){assert(h==(void*)0x10); sym=s; return nosym?0:(void*)fl;}
int dlclose(void *h){assert(h==(void*)0x10); closes++; return 0;}
static void rs(void){opens=closes=calls=nolib=nosym=0;got=0;}
int main(void){
 names[0]=0; names[1]="libnvg_abi.dylib"; names[2]="/x/other.dylib"; names[3]="/a/b/libnvg_abi.dylib"; cnt=4;
 rs(); nvg_facade_flush("why"); assert(opens==1&&calls==1&&closes==1&&!strcmp(got,"why")&&opened==names[3]&&mode_ok&&!strcmp(sym,"nvg_vfd_note_flush"));
 names[2]="/c/libnvg_abi.dylib"; rs(); nvg_facade_flush("w"); assert(opens==1&&calls==1&&opened==names[2]);
 rs(); nolib=1; nvg_facade_flush("w"); assert(opens==1&&calls==0&&closes==0);
 rs(); nosym=1; nvg_facade_flush("w"); assert(calls==0&&closes==1&&opens==1);
 cnt=2; rs(); nvg_facade_flush("w"); assert(opens==0&&calls==0);
 cnt=0; rs(); nvg_facade_flush("w"); assert(opens==0);
}
