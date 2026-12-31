// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvgsel_log_add (kernel/gpusel/src/nvgsel_core.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/gpusel/src/nvgsel_core.c"

int main(void){
 struct nvgsel_log l; memset(&l,0,sizeof l);
 struct nvgsel_gpu g; memset(&g,0,sizeof g); g.id=0x1234567890ull; g.ours=5;
 nvgsel_log_add(NULL,1,"a",NVGSEL_REQ_ID,&g);
 memset(&l.e[0],0xff,sizeof l.e[0]);
 nvgsel_log_add(&l,7,"abcdefghijklmnopqrstuvwxyzabcdefghijklmnopqrstuvwxyzabcdefghijklmnopqrstuvwxyz",NVGSEL_REQ_ID,&g);
 assert(l.seq==1&&l.e[0].seq==1&&l.e[0].pid==7&&l.e[0].kind==NVGSEL_REQ_ID&&l.e[0].granted_ours==1&&l.e[0].granted_id==g.id);
 assert(strlen(l.e[0].proc)==sizeof(l.e[0].proc)-1);
 assert(l.e[0].proc[0]=='a');
 g.ours=0; nvgsel_log_add(&l,8,NULL,NVGSEL_REQ_DEFAULT,&g); assert(l.e[1].granted_ours==0&&l.e[1].proc[0]==0&&l.e[1].seq==2);
 nvgsel_log_add(&l,9,"x",NVGSEL_REQ_DEFAULT,NULL); assert(l.e[2].granted_ours==2&&l.e[2].granted_id==0&&!strcmp(l.e[2].proc,"x"));
 for(unsigned i=3;i<NVGSEL_LOG_N+1;i++) nvgsel_log_add(&l,100+i,"y",NVGSEL_REQ_DEFAULT,NULL);
 assert(l.seq==NVGSEL_LOG_N+1&&l.e[0].seq==NVGSEL_LOG_N+1&&l.e[0].pid==100+NVGSEL_LOG_N);
 return 0;}
