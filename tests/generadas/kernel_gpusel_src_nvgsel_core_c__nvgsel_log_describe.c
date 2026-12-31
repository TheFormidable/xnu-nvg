// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvgsel_log_describe (kernel/gpusel/src/nvgsel_core.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/gpusel/src/nvgsel_core.c"


int main(void){
 struct nvgsel_log l; memset(&l,0,sizeof l); char b[2048];
 struct nvgsel_gpu g; memset(&g,0,sizeof g); g.id=0xabc; g.ours=1;
 memset(b,'#',sizeof b);
 assert(nvgsel_log_describe(&l,5,NULL,10)==0); assert(nvgsel_log_describe(&l,5,b,0)==0&&b[0]=='#');
 assert(nvgsel_log_describe(NULL,5,b,sizeof b)==0&&b[0]==0);
 b[0]='#'; assert(nvgsel_log_describe(&l,5,b,sizeof b)==0&&b[0]==0);
 nvgsel_log_add(&l,10,"a",NVGSEL_REQ_DEFAULT,&g);
 g.ours=0; nvgsel_log_add(&l,0,"b",NVGSEL_REQ_NOT_HEADLESS,&g);
 nvgsel_log_add(&l,30,"c",(enum nvgsel_req_kind)5,NULL);
 const char *all="30:c:?>none;0:b:not-headless>0xabc/other;10:a:default>0xabc/ours";
 assert(nvgsel_log_describe(&l,99,b,sizeof b)==strlen(all)&&!strcmp(b,all));
 nvgsel_log_describe(&l,1,b,sizeof b); assert(!strcmp(b,"30:c:?>none"));
 assert(nvgsel_log_describe(&l,0,b,sizeof b)==0&&!b[0]);
 assert(nvgsel_log_describe(&l,99,b,5)==4&&!strcmp(b,"30:c"));
 assert(nvgsel_log_describe(&l,99,b,1)==0&&!b[0]);
 memset(&l,0,sizeof l);
 for(unsigned i=1;i<=NVGSEL_LOG_N+2;i++) nvgsel_log_add(&l,i,"p",NVGSEL_REQ_ID,NULL);
 nvgsel_log_describe(&l,999,b,sizeof b);
 unsigned n=1; for(char*c=b;*c;c++) if(*c==';') n++;
 assert(n==NVGSEL_LOG_N); assert(!strncmp(b,"34:p:id>none;33:",16)); assert(!strcmp(b+strlen(b)-12,";3:p:id>none"));
 memset(&l,0,sizeof l); nvgsel_log_add(&l,4294967295u,"q",NVGSEL_REQ_LOW_POWER,NULL); nvgsel_log_add(&l,1,"q",NVGSEL_REQ_HIGH_PERF,NULL);
 nvgsel_log_describe(&l,9,b,sizeof b); assert(!strcmp(b,"1:q:high-perf>none;4294967295:q:low-power>none"));
 return 0;}
