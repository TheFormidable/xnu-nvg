// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_root_fan_helper_self (native/nvg_root.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/nvg_root.h"

static unsigned F;static int csrc,pprc,badstat;static const char*P;
int csops(pid_t pid,unsigned op,void*a,size_t n){assert(pid==getpid()&&op==0&&n==4);*(unsigned*)a=F;return csrc;}
int proc_pidpath(int pid,void*b,uint32_t n){assert(pid==getpid());if(pprc<=0&&pprc!=1)return pprc;strcpy(b,P);return pprc==1?(int)strlen(P):pprc;}
int lstat(const char*p,struct stat*s){memset(s,0,sizeof*s);s->st_uid=0;s->st_mode=(!strcmp(p,NVG_ROOT_FAN_EXE)?S_IFREG:S_IFDIR)|0755;return badstat;}
int main(void){
    F=1;pprc=1;P=NVG_ROOT_FAN_EXE;assert(nvg_root_fan_helper_self()==1);
    csrc=-1;assert(!nvg_root_fan_helper_self());csrc=0;
    pprc=0;assert(!nvg_root_fan_helper_self());pprc=-1;assert(!nvg_root_fan_helper_self());pprc=1;
    F=0;assert(!nvg_root_fan_helper_self());F=1;
    badstat=-1;assert(!nvg_root_fan_helper_self());badstat=0;
    P="/tmp/x";assert(!nvg_root_fan_helper_self());
    return 0;}
