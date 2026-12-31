// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de out2 (kernel/accel/control/nvga_ctl_all.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/accel/control/nvga_ctl_all.c"

static size_t rd(const char*p,char*b,size_t m){FILE*f=fopen(p,"r");assert(f);size_t n=fread(b,1,m,f);fclose(f);return n;}
int main(void){ char b[64]; assert(freopen("o","w",stdout)); static char vb[4096],vl[4096]; setvbuf(stdout,vb,_IOFBF,sizeof vb);
 FILE*l=fopen("l","w"); assert(l); setvbuf(l,vl,_IOFBF,sizeof vl);
 out2(l,"hola!",4); assert(rd("o",b,64)==4 && !memcmp(b,"hola",4)); assert(rd("l",b,64)==4 && !memcmp(b,"hola",4));
 out2(0,"xy",2); assert(rd("o",b,64)==6); assert(rd("l",b,64)==4); return 0;}
