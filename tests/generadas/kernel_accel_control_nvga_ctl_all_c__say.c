// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de say (kernel/accel/control/nvga_ctl_all.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/accel/control/nvga_ctl_all.c"

static size_t rd(const char*p,char*b,size_t m){FILE*f=fopen(p,"r");assert(f);size_t n=fread(b,1,m,f);fclose(f);return n;}
int main(void){ static char b[8192],big[3000]; assert(freopen("o","w",stdout)); FILE*l=fopen("l","w"); assert(l);
 say(l,"%s=%d","a",7); assert(rd("l",b,8192)==3 && !memcmp(b,"a=7",3)); assert(rd("o",b,8192)==3);
 say(l,"%s",""); assert(rd("l",b,8192)==3);
 say(l,"x"); assert(rd("l",b,8192)==4);
 memset(big,'q',1024); say(l,"%s",big); assert(rd("l",b,8192)==4+1023); assert(!memchr(b,0,4+1023));
 memset(big,'r',1023); big[1023]=0; say(0,"%s",big); assert(rd("o",b,8192)==4+1023+1023);
 memset(big,'s',2999); say(l,"%s",big); assert(rd("l",b,8192)==4+1023+1023); return 0;}
