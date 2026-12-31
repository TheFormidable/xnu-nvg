// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de all_self_path (kernel/accel/control/nvga_ctl_all.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/accel/control/nvga_ctl_all.c"

static const char *fp; static int fe;
int _NSGetExecutablePath(char *b, uint32_t *n){ if(fe) return -1; assert(*n>strlen(fp)); strcpy(b,fp); return 0; }
int main(void){
 char o[4096];
 fp="/bin/../bin/sh"; assert(all_self_path(o,sizeof o)==0); assert(!strcmp(o,"/bin/sh"));
 fp="/no/such/x"; o[0]=0; assert(all_self_path(o,sizeof o)==0); assert(!strcmp(o,fp));
 assert(all_self_path(o,strlen(fp)+1)==0);
 assert(all_self_path(o,strlen(fp))==-1);
 assert(all_self_path(o,3)==-1);
 fe=1; assert(all_self_path(o,sizeof o)==-1);
 return 0;}
