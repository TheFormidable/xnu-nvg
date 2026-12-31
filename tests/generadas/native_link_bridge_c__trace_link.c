// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de trace_link (native/link_bridge.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/link_bridge.c"

#include <assert.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
static char out[4096];static int p_[2]={-1,-1};
static void cap_init(void){assert(!pipe(p_));dup2(p_[1],2);fcntl(p_[0],F_SETFL,O_NONBLOCK);}
static int got(void){ssize_t n=read(p_[0],out,sizeof out-1);if(n<0)n=0;out[n]=0;return (int)n;}
int main(void){cap_init();
 errno=5;trace_link("op","n","v",1,1);assert(got()==0);
 atomic_store(&trace_budget,2);errno=33;trace_link("dlsym","foo","GLIBC",0x1f,1);assert(errno==33);got();
 assert(!strcmp(out,"NVG_LINK op=dlsym name=foo version=GLIBC flags=0x1f ok=1\n"));assert(atomic_load(&trace_budget)==1);
 trace_link("o",NULL,NULL,0,0);got();assert(!strcmp(out,"NVG_LINK op=o name=(null) version= flags=0x0 ok=0\n"));
 trace_link("o","x",NULL,0,0);assert(got()==0&&atomic_load(&trace_budget)==0);return 0;}
