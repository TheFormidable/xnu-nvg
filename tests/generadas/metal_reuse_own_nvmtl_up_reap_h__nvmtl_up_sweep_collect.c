// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvmtl_up_sweep_collect (metal/reuse-own/nvmtl_up_reap.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/reuse-own/nvmtl_up_reap.h"

#include <assert.h>
static int calls;
static int pr(void *ctx,void *body){ calls++; assert(ctx==&calls); return *(int*)body; }
static nvmtl_up_rec r[10]; static int v[10]; static nvmtl_up_fifo f; static nvmtl_up_rec *out[10];
static unsigned run(const char *s,unsigned max){ memset(&f,0,sizeof f); calls=0;
 for(int i=0;s[i];i++){ v[i]=s[i]-'0'; nvmtl_up_rec_init(&r[i],&v[i]); nvmtl_up_fifo_push(&f,&r[i]); }
 return nvmtl_up_sweep_collect(&f,max,pr,&calls,out); }
int main(void){
 assert(run("",4)==0&&calls==0);
 assert(run("110",4)==2); assert(out[0]==&r[0]&&out[1]==&r[1]&&r[0].st==NVMTL_UP_BUSY&&r[1].st==NVMTL_UP_BUSY&&!r[0].linked&&r[2].linked&&r[2].st==0&&f.head==&r[2]&&f.n==1&&calls==3);
 assert(run("111",2)==2&&calls==2&&f.head==&r[2]&&r[2].st==0);
 assert(run("2121",4)==2); assert(out[0]==&r[1]&&out[1]==&r[3]&&r[0].st==0&&!r[0].linked&&r[2].st==0&&!r[2].linked&&f.n==0);
 assert(run("31",4)==0&&calls==1&&f.n==2);
 assert(run("01",4)==0&&calls==1);
 assert(run("222221",2)==0&&calls==4&&f.head==&r[4]&&f.n==2);
 assert(run("22211",2)==1&&calls==4&&out[0]==&r[3]);
 assert(run("1",0)==0&&calls==0);
 return 0;}
