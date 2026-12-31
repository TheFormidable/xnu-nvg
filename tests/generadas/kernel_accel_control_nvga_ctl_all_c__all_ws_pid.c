// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de all_ws_pid (kernel/accel/control/nvga_ctl_all.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/accel/control/nvga_ctl_all.c"

static int npid=3, pids_[3]={0,10,20}, shortf, second; static const char *nm[3]={"WindowServer","other","WindowServer"};
int proc_listallpids(void *b,int sz){ if(!b) return npid; second++; assert(npid>0); assert(sz==(int)((npid+64)*sizeof(int)));
 for(int i=0;i<npid;i++) ((int*)b)[i]=pids_[i]; return npid; }
int proc_pidinfo(int pid,int f,uint64_t a,void *b,int sz){ assert(f==PROC_PIDT_SHORTBSDINFO); assert(pid>0);
 struct proc_bsdshortinfo *bi=b; memset(bi,0,sz);
 for(int i=0;i<3;i++) if(pids_[i]==pid) strncpy(bi->pbsi_comm,nm[i],sizeof bi->pbsi_comm);
 return shortf? sz-1 : sz; }
int main(void){
 assert(all_ws_pid()==20);
 pids_[1]=15; nm[1]="WindowServer"; assert(all_ws_pid()==15);
 nm[1]=nm[2]="x"; assert(all_ws_pid()==0);
 nm[2]="WindowServer"; shortf=1; assert(all_ws_pid()==0); shortf=0;
 second=0; npid=0; assert(all_ws_pid()==0); assert(!second);
 npid=-1; assert(all_ws_pid()==0); assert(!second);
 npid=1; pids_[0]=7; nm[0]="WindowServer"; assert(all_ws_pid()==7);
 return 0;}
