// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvgau_ports_describe (kernel/audio/src/nvgau_core.c), escrita por Claude */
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
 static struct { struct nvgau_ports t; struct nvgau_port extra; } s; char b[200];
 assert(!nvgau_ports_describe(&s.t,0,10)); b[0]='#'; assert(!nvgau_ports_describe(&s.t,b,0)&&b[0]=='#');
 assert(!nvgau_ports_describe(0,b,200)&&!b[0]); b[0]='#'; assert(!nvgau_ports_describe(&s.t,b,200)&&!b[0]);
 s.extra.used=1;
 struct nvgau_port*p=&s.t.p[0]; p->used=1; p->id=0x1a; p->conn=0; p->connected=1; p->audio_on=1; p->eld_len=64; p->eld[5]=0x30; p->caps.name_len=3; strcpy(p->caps.name,"MSI");
 p=&s.t.p[5]; p->used=1; p->id=0; p->conn=1;
 p=&s.t.p[15]; p->used=1; p->id=2; p->conn=1; p->connected=1;
 const char*w="0x1a:HDMI:audio eld=64 sad=3 name=MSI;0x0:DP:off;0x2:DP:no-audio";
 assert(nvgau_ports_describe(&s.t,b,200)==strlen(w)&&!strcmp(b,w));
 s.t.p[0].caps.name_len=0; assert(nvgau_ports_describe(&s.t,b,200)&&!strstr(b,"name"));
 memset(b,'#',200); assert(nvgau_ports_describe(&s.t,b,5)==4&&!strcmp(b,"0x1a")&&b[5]=='#');
 assert(!nvgau_ports_describe(&s.t,b,1)&&!b[0]);
}
