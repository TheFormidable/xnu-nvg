// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_ue_raw (metal/video/nvg_bits.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/video/nvg_bits.h"


#include <assert.h>
#include <string.h>
int main(void){nvg_br b;int nb=-1;
 uint8_t d[2]={0xA6,0x40}; /* 1 010 011 00100 0000 */
 nvg_br_init(&b,d,2);assert(nvg_ue_raw(&b,&nb)==0&&nb==1);assert(nvg_ue_raw(&b,&nb)==1&&nb==3);
 assert(nvg_ue_raw(&b,&nb)==2&&nb==3);assert(nvg_ue_raw(&b,&nb)==3&&nb==5&&!b.err&&b.pos==12);
 nb=-1;assert(nvg_ue_raw(&b,&nb)==0&&b.err&&nb==-1);
 uint8_t z[12];memset(z,0,sizeof z);z[4]=0x80; /* 32 zeros then 1 */
 memset(z+5,0,7);nvg_br_init(&b,z,12);nb=-1;assert(nvg_ue_raw(&b,&nb)==0xffffffffu&&!b.err&&nb==65&&b.pos==65);
 memset(z,0,sizeof z);z[4]=0x40; /* 33 zeros */
 nvg_br_init(&b,z,12);nb=-1;assert(nvg_ue_raw(&b,&nb)==0&&b.err&&nb==-1&&b.pos==33);
 b.err=1;b.pos=0;assert(nvg_ue_raw(&b,&nb)==0&&b.pos==0);
 uint8_t t[1]={0x01};nvg_br_init(&b,t,1);nb=-1;nvg_ue_raw(&b,&nb);assert(b.err);return 0;}
