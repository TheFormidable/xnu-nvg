// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_link_worker_path (native/link_bridge.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/link_bridge.c"

#include <assert.h>
int main(void){char big[5000];memset(big,'a',4999);big[0]='/';big[4999]=0;
 assert(nvg_link_worker_path(0,"/a")==22);assert(nvg_link_worker_path(MODULES+1,"/a")==22);
 assert(nvg_link_worker_path(1,NULL)==22);assert(nvg_link_worker_path(1,"a/b")==22);
 struct module*m=&modules[1];strcpy(m->name,"lib.so");m->map.dynamic=(void*)1;
 assert(nvg_link_worker_path(1,"/d/lib.so")==22);worker_scope=1;assert(nvg_link_worker_path(1,"/d/lib.so")==22);
 worker_scope=0;frozen=1;assert(nvg_link_worker_path(1,"/d/lib.so")==22);worker_scope=1;
 m->map.dynamic=NULL;assert(nvg_link_worker_path(1,"/d/lib.so")==22);m->map.dynamic=(void*)1;
 assert(nvg_link_worker_path(1,"/d/other.so")==22);assert(nvg_link_worker_path(1,"/lib.so/")==22);assert(m->path[0]==0);
 static char longp[5000];memset(longp,'/',4096);strcpy(longp+4095-7,"/lib.so");assert(strlen(longp)==4095);
 assert(nvg_link_worker_path(1,"/d/lib.so")==0&&!strcmp(m->path,"/d/lib.so")&&m->map.name==m->path);
 assert(nvg_link_worker_path(1,"/e/lib.so")==22&&!strcmp(m->path,"/d/lib.so"));
 m->path[0]=0;assert(nvg_link_worker_path(1,longp)==0);m->path[0]=0;
 char l3[4200];memset(l3,'/',4200);strcpy(l3+4096-7,"/lib.so");assert(strlen(l3)==4096);
 assert(nvg_link_worker_path(1,l3)==22);
 struct module*z=&modules[MODULES];strcpy(z->name,"z");z->map.dynamic=(void*)1;assert(nvg_link_worker_path(MODULES,"/z")==0);
 assert(pthread_mutex_trylock(&lock)==0);return 0;}
