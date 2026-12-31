// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvgau_eld_build (kernel/audio/src/nvgau_core.c), escrita por Claude */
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
 struct nvgau_caps c={0}; uint8_t o[NVGAU_ELD_MAX+4];
 c.basic_audio=1; c.is_hdmi=1;
 assert(!nvgau_eld_build(0,0,0,o,256)&&!nvgau_eld_build(&c,0,0,0,256)&&!nvgau_eld_build(&c,0,0,o,255)&&!nvgau_eld_build(&c,(enum nvgau_conn)2,0,o,256));
 memset(o,0xaa,sizeof o);
 assert(nvgau_eld_build(&c,NVGAU_CONN_HDMI,0x0807060504030201ull,o,256)==24);
 assert(o[0]==0x10&&o[1]==0&&o[2]==5&&o[3]==0&&o[4]==0x60&&o[5]==0x10&&o[6]==0&&o[7]==1);
 for(int i=0;i<8;i++)assert(o[8+i]==i+1);
 assert(o[20]==9&&o[21]==7&&o[22]==7&&o[23]==0&&o[255]==0&&o[256]==0xaa);
 c.supports_ai=1; c.audio_sync=33; c.speaker_alloc=0xcf; c.sad_count=2; c.mfg[0]=11; c.mfg[1]=12; c.product[0]=13; c.product[1]=14;
 memcpy(c.sad,"abcdef",6); c.name_len=3; memcpy(c.name,"XYZ",3);
 assert(nvgau_eld_build(&c,NVGAU_CONN_DP,0,o,256)==32);
 assert(o[2]==7&&o[4]==0x63&&o[5]==0x26&&o[6]==33&&o[7]==0x4f&&o[16]==11&&o[17]==12&&o[18]==13&&o[19]==14&&!memcmp(o+20,"XYZabcdef",9)&&o[29]==0);
 c.name_len=20; memset(c.name,'n',16); c.sad_count=15;
 assert(nvgau_eld_build(&c,NVGAU_CONN_DP,0,o,256)==84); assert(o[4]==0x70&&o[2]==20&&o[35]=='n');
 c.sad_count=0; c.basic_audio=0; assert(!nvgau_eld_build(&c,NVGAU_CONN_DP,0,o,256));
}
