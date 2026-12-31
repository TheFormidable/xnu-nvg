// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvgau_port_remove (kernel/audio/src/nvgau_core.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/audio/src/nvgau_core.c"

#include <assert.h>
#include <string.h>
static uint8_t E[512];
__attribute__((unused)) static void fix(uint8_t*b){unsigned s=0;for(int i=0;i<127;i++)s+=b[i];b[127]=(uint8_t)(0u-s);}
__attribute__((unused)) static void base(int ext){static const uint8_t m[8]={0,255,255,255,255,255,255,0};memset(E,0,sizeof E);memcpy(E,m,8);E[8]=1;E[9]=2;E[10]=3;E[11]=4;E[126]=ext;fix(E);}
__attribute__((unused)) static void name(int o,const char*s){E[o+3]=0xfc;memset(E+o+5,' ',13);memcpy(E+o+5,s,strlen(s));fix(E);}
/* CTA: SAD, speaker, HDMI VSDB */
__attribute__((unused)) static void cta(int k){uint8_t*b=E+128*k;memset(b,0,128);b[0]=2;b[1]=3;b[2]=23;b[3]=0x40;
 static const uint8_t db[]={0x23,9,7,7,0x83,0x05,0,0,0x6a,0x03,0x0c,0,0x10,0,0x80,0,0x80,0,7}; memcpy(b+4,db,sizeof db); fix(b);}
int main(void){
 static struct nvgau_ports t,z;
 assert(!nvgau_port_remove(0,1)&&!nvgau_port_remove(&t,1)&&!memcmp(&t,&z,sizeof t));
 t.p[0].used=1;t.p[0].id=1;t.p[0].connected=1; assert(nvgau_port_remove(&t,1)==NVGAU_CH_REMOVED&&!memcmp(&t,&z,sizeof t));
 t.p[3].used=1;t.p[3].id=1;t.p[3].audio_on=1; assert(nvgau_port_remove(&t,1)==NVGAU_CH_AUDIO_OFF&&!t.p[3].used);
 t.p[3].used=1;t.p[3].id=1;t.p[3].audio_on=1;t.p[3].connected=1; assert(nvgau_port_remove(&t,1)==(NVGAU_CH_REMOVED|NVGAU_CH_AUDIO_OFF));
}
