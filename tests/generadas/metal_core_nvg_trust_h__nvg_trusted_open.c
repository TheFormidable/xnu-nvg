// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_trusted_open (metal/core/nvg_trust.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/core/nvg_trust.h"

static void mk(const char*p,int mode){int f=open(p,O_CREAT|O_WRONLY|O_TRUNC,0600);assert(f>=0);assert(write(f,"x",1)==1);assert(!fchmod(f,mode));close(f);}
static void ok(const char*p){int f=nvg_trusted_open(p);assert(f>=0);char c=0;assert(read(f,&c,1)==1);assert(fcntl(f,F_GETFD)&FD_CLOEXEC);assert(fcntl(f,F_GETFL)&O_NONBLOCK);assert((fcntl(f,F_GETFL)&O_ACCMODE)==O_RDONLY);close(f);}
static int nfd(void){int f=dup(0);close(f);return f;}
static void no(const char*p){int a=nfd();assert(nvg_trusted_open(p)==-1);assert(nfd()==a);}
int main(void){
 mk("a",0600);ok("a");mk("b",0644);ok("b");mk("c",0400+0200+0040+0004);ok("c");
 mk("g",0620);no("g");mk("o",0602);no("o");mk("go",0666);no("go");
 assert(!symlink("a","l"));no("l");
 no("missing");assert(!mkdir("d",0700));no("d");
 assert(!mkfifo("p",0600));no("p");
 no("/dev/null");
 assert(!link("b","h"));no("b");no("h");assert(!unlink("h"));ok("b");
 struct stat st;if(!stat("/private/etc/hosts",&st)&&st.st_uid==0&&st.st_nlink==1&&!(st.st_mode&022)){int f=nvg_trusted_open("/private/etc/hosts");assert(f>=0);close(f);}
 return 0;}
