// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_ddc_reply_len (kernel/xnu/include/nvg_ddc.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/xnu/include/nvg_ddc.h"


int main(void){
 unsigned char b[3]={0x6e,0x88,0};
 assert(nvg_ddc_reply_len(b,64)==11);assert(nvg_ddc_reply_len(b,11)==11);assert(nvg_ddc_reply_len(b,10)==10);assert(nvg_ddc_reply_len(b,3)==3);
 assert(nvg_ddc_reply_len(b,2)==2);assert(nvg_ddc_reply_len(b,0)==0);
 b[1]=0x80;assert(nvg_ddc_reply_len(b,3)==3);assert(nvg_ddc_reply_len(b,4)==3);assert(nvg_ddc_reply_len(b,2)==2);
 b[1]=0x7f;assert(nvg_ddc_reply_len(b,64)==64);
 b[1]=0xff;assert(nvg_ddc_reply_len(b,200)==130);
 assert(nvg_ddc_reply_len(NULL,2)==2);assert(nvg_ddc_reply_len(NULL,1)==1);assert(nvg_ddc_reply_len(NULL,0)==0);
 return 0;}
