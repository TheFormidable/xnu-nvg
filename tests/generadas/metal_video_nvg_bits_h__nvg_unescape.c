// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_unescape (metal/video/nvg_bits.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/video/nvg_bits.h"

#include <assert.h>
#include <string.h>
static void t(const char*in,size_t n,const char*w,size_t wn){uint8_t o[32];memset(o,0xEE,32);assert(nvg_unescape((const uint8_t*)in,n,o)==wn);assert(!memcmp(o,w,wn));assert(o[wn]==0xEE);}
int main(void){
 t("",0,"",0);t("\0\0\3\1",4,"\0\0\1",3);t("\0\3\1",3,"\0\3\1",3);t("\3\0\0",3,"\3\0\0",3);
 t("\0\0\3\0\0\3",6,"\0\0\0\0",4);t("\0\0\3\3",4,"\0\0\3",3);t("\0\0\0\3",4,"\0\0\0",3);
 t("\0\1\0\3",4,"\0\1\0\3",4);t("\0\0\3\0\3",5,"\0\0\0\3",4);t("\0\0\2\3",4,"\0\0\2\3",4);return 0;}
