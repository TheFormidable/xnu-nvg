// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvxnu_xid_of (kernel/xnu/include/nvxnu_lograte.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/xnu/include/nvxnu_lograte.h"

int main(void){
 assert(nvxnu_xid_of(NULL)==-1);assert(nvxnu_xid_of("")==-1);assert(nvxnu_xid_of("hola")==-1);
 assert(nvxnu_xid_of("NVRM: Xid (PCI:0000:01:00): 69, pid=1")==69);assert(nvxnu_xid_of("Xid (a):8")==8);assert(nvxnu_xid_of("Xid (a):   90")==90);
 const char*bad[]={"Xid","Xid ","Xi (a): 1","Xid[a): 1","Xid_(a): 1","Xie (a): 1","xid (a): 1","Xjd (a): 1","Xid (abc","Xid (a)","Xid (a) 12","Xid (a):","Xid (a): x","Xid (a): /","Xid (a): :","XXi"};
 for(unsigned i=0;i<sizeof bad/sizeof *bad;i++)assert(nvxnu_xid_of(bad[i])==-1);
 assert(nvxnu_xid_of("Xid (a): 0")==0);assert(nvxnu_xid_of("Xid (a): 9:")==9);assert(nvxnu_xid_of("Xid (a): 1/")==1);
 int n=nvxnu_xid_of("Xid (a): 99999999999999");assert(n==999999);
 assert(nvxnu_xid_of("Xid (a): 100000" "7")==100000);
 return 0;}
