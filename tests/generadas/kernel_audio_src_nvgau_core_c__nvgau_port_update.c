// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvgau_port_update (kernel/audio/src/nvgau_core.c), escrita por Claude */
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
 static struct nvgau_ports t; enum nvgau_status e=NVGAU_ERR_ARGS;
 base(1);cta(1);
 assert(nvgau_port_update(0,1,0,1,E,256,&e)==0&&e==NVGAU_ERR_ARGS);
 e=0; assert(!nvgau_port_update(&t,1,(enum nvgau_conn)2,1,E,256,&e)&&e==NVGAU_ERR_ARGS&&!t.p[0].used);
 assert(!nvgau_port_update(0,1,0,1,E,256,0));
 assert(nvgau_port_update(&t,1,NVGAU_CONN_DP,1,E,256,&e)==(NVGAU_CH_ADDED|NVGAU_CH_AUDIO_ON)&&e==0);
 struct nvgau_port*p=&t.p[0];
 assert(p->used&&p->id==1&&p->conn==1&&p->connected==1&&p->audio_on==1&&p->eld_len>0&&p->eld[0]==0x10&&p->caps.sad_count==1&&p->eld[8]==1);
 assert(nvgau_port_update(&t,1,1,1,E,256,0)==0);
 assert(nvgau_port_update(&t,1,NVGAU_CONN_HDMI,1,E,256,&e)==NVGAU_CH_ELD);
 E[128+5]=10; fix(E+128); assert(nvgau_port_update(&t,1,0,1,E,256,&e)==NVGAU_CH_ELD);
 assert(nvgau_port_update(&t,1,0,0,E,256,&e)==(NVGAU_CH_REMOVED|NVGAU_CH_AUDIO_OFF)&&e==0&&!p->connected&&!p->audio_on&&!p->eld_len&&!p->eld[0]&&!p->caps.has_cta);
 assert(nvgau_port_update(&t,1,0,1,0,0,&e)==NVGAU_CH_ADDED&&!p->audio_on&&e==0&&!p->caps.has_cta);
 assert(nvgau_port_update(&t,1,0,1,E,100,&e)==0&&e==NVGAU_ERR_EDID&&!p->eld_len);
 e=0; base(0); assert(!nvgau_port_update(&t,1,0,1,E,128,&e)&&e==NVGAU_NO_AUDIO);
 assert(!nvgau_port_update(&t,1,0,1,E,128,0));
 assert(!nvgau_port_update(&t,1,0,1,E,100,0));
 for(int i=2;i<17;i++)nvgau_port_update(&t,i,0,0,0,0,0);
 e=0; assert(!nvgau_port_update(&t,99,0,1,0,0,&e)&&e==NVGAU_ERR_ARGS); assert(!nvgau_port_update(&t,99,0,1,0,0,0));
}
