// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvgau_edid_parse (kernel/audio/src/nvgau_core.c), escrita por Claude */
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
 struct nvgau_caps c; base(0);
 assert(nvgau_edid_parse(0,128,&c)==NVGAU_ERR_ARGS&&nvgau_edid_parse(E,128,0)==NVGAU_ERR_ARGS);
 memset(&c,0xff,sizeof c); assert(nvgau_edid_parse(E,127,&c)==NVGAU_ERR_EDID&&!c.has_cta&&!c.name_len);
 assert(nvgau_edid_parse(E,128,&c)==0&&c.mfg[0]==1&&c.mfg[1]==2&&c.product[0]==3&&c.product[1]==4&&!c.has_cta&&!c.name_len);
 E[0]=1; fix(E); assert(nvgau_edid_parse(E,128,&c)==NVGAU_ERR_EDID);
 base(0); E[127]++; assert(nvgau_edid_parse(E,128,&c)==NVGAU_ERR_EDID);
 for(int o=54;o<=108;o+=18){base(0);name(o,"ABC"); assert(!nvgau_edid_parse(E,128,&c)&&c.name_len==3&&!strcmp(c.name,"ABC"));}
 for(int i=0;i<3;i++){base(0);name(54,"ABC");E[54+i]=1;fix(E); assert(!nvgau_edid_parse(E,128,&c)&&!c.name_len);}
 base(0);name(54,"ABC");E[57]=0xfd;fix(E); assert(!nvgau_edid_parse(E,128,&c)&&!c.name_len);
 base(1);cta(1); assert(!nvgau_edid_parse(E,256,&c)&&c.has_cta&&c.sad_count==1&&c.is_hdmi);
 assert(!nvgau_edid_parse(E,255,&c)&&!c.has_cta);
 base(0);cta(1); assert(!nvgau_edid_parse(E,256,&c)&&!c.has_cta);
 base(1);cta(1);E[128+127]++; assert(!nvgau_edid_parse(E,256,&c)&&!c.has_cta);
 base(1);cta(1);E[128]=3;fix(E+128); assert(!nvgau_edid_parse(E,256,&c)&&!c.has_cta);
 base(2);cta(1);E[128]=3;fix(E+128);cta(2); assert(!nvgau_edid_parse(E,384,&c)&&c.has_cta);
 base(2);cta(1);cta(2);E[256+1]=1;fix(E+256); assert(!nvgau_edid_parse(E,384,&c)&&c.cta_rev==3);
}
