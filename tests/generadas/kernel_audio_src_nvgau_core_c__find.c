// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de find (kernel/audio/src/nvgau_core.c), escrita por Claude */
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
 static struct nvgau_ports t; int f=0;
 assert(!find(&t,5,0,&f)&&!f);
 struct nvgau_port*a=find(&t,5,1,&f); assert(a==&t.p[0]&&a->used==1&&a->id==5&&f==1);
 f=0; a->eld_len=3; assert(find(&t,5,1,&f)==a&&!f&&a->eld_len==3&&find(&t,5,0,0)==a);
 t.p[2].used=1; t.p[2].id=9; assert(find(&t,9,0,0)==&t.p[2]);
 t.p[1].eld_len=7; assert(find(&t,0,1,0)==&t.p[1]&&t.p[1].eld_len==0&&t.p[1].used==1);
 assert(!find(&t,77,0,0));
 for(int i=0;i<16;i++){t.p[i].used=1;t.p[i].id=100+i;}
 assert(!find(&t,5,1,&f)&&!f&&find(&t,115,0,0)==&t.p[15]);
}
