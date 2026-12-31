// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_io_log (native/io_trace.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/io_trace.h"


#include <assert.h>
#include <unistd.h>
#include <stdlib.h>
#include <fcntl.h>
static char out[8192];
static size_t cap(const char*op,const char*path,size_t lim,long rc,int ge,unsigned long d){
 static int p[2]={-1,-1};if(p[0]<0){assert(!pipe(p));dup2(p[1],2);fcntl(p[0],F_SETFL,O_NONBLOCK);}
 nvg_io_log(op,path,lim,rc,ge,d);ssize_t n=read(p[0],out,sizeof out-1);if(n<0)n=0;out[n]=0;return n;}
#define OK(c) do{if(!(c)){printf("fail %d [%s]\n",__LINE__,out);abort();}}while(0)
int main(void){
 atomic_store(&nvg_io_budget,100);
 errno=33;cap("open","/a",100,-1,2,255);assert(errno==33);
 OK(!strcmp(out,"NVG_IO op=open rc=-1 guest_errno=2 detail=0xff text=\"/a\"\n"));
 cap("x","a\nb\\\"\x7f\x80 ~\x1f",100,0,9,0);
 OK(!strcmp(out,"NVG_IO op=x rc=0 guest_errno=0 detail=0x0 text=\"a\\x0ab\\x5c\\x22\\x7f\\x80 ~\\x1f\"\n"));
 cap("x","abcdef",3,5,9,1);OK(!strcmp(out,"NVG_IO op=x rc=5 guest_errno=0 detail=0x1 text=\"abc\"\n"));
 cap("x",NULL,3,0,0,0);OK(!strcmp(out,"NVG_IO op=x rc=0 guest_errno=0 detail=0x0 text=\"(null)\"\n"));
 static char big[5000];memset(big,'q',4999);size_t n=cap("x",big,5000,0,0,0);OK(n>2000&&n<=2048&&out[n-1]=='\n'&&out[n-2]=='"'&&strlen(out)==n);
 memset(big,1,4999);n=cap("x",big,5000,0,0,0);OK(n>2000&&n<=2048&&out[n-1]=='\n'&&out[n-2]=='"'&&out[n-3]=='1'&&strlen(out)==n);
 memset(big,'o',4999);n=cap(big,"/p",5,0,0,0);OK(n<=2048&&n>2000&&out[n-1]=='\n'&&out[n-2]=='"'&&strlen(out)==n);
 atomic_store(&nvg_io_budget,1);OK(cap("x","y",1,0,0,0)>0);OK(cap("x","y",1,0,0,0)==0);return 0;}
