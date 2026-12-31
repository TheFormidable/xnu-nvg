// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_dlopen (native/link_bridge.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/link_bridge.c"

#include <unistd.h>

#define B 0x10000000ul
static struct nvg_phdr PH[2]={{1,0,0,0,0,0x1000,0x2000,0},{2,0,0,0x100,0,0x20,0x20,0}};
static void mod(unsigned id,const char*n,const char*so){assert(!nvg_link_register(id,n,so));}
static void img(unsigned id,uintptr_t b){assert(!nvg_link_image(id,b,0x3000,PH,2));}
static int ok_loader(unsigned id){img(id,B+0x100000*id);assert(!nvg_link_dynamic(id,B+0x100000*id+0x100));return nvg_link_publish(id);}
static int calls,mode,lastfd=-1;
static int ld(unsigned i){calls++; if(mode==1){ok_loader(i);return 1;} if(mode==2)return 0; return ok_loader(i);}
static int res(int fd,char*out,size_t n){assert(n==NAME); lastfd=fd; if(fd==3||fd==0){strcpy(out,"liba.so");return 0;} if(fd==4){strcpy(out,"liba.so");return 1;}
 if(fd==5){memset(out,'a',n);return 0;} if(fd==6){strcpy(out,"/x/liba.so");return 0;} return 1;}
static void no(const char*n,int f){assert(!nvg_dlopen(n,f)); assert(nvg_dlerror());}
int main(void){
 mod(1,"liba.so","liba.so.1"); mod(128,"libz.so","libz.so.1"); assert(!nvg_link_defer(2,"libd.so","libd.so.1",ld)); assert(!nvg_link_defer(3,"libe.so","libe.so.1",ld)); assert(!nvg_link_defer(4,"libf.so","libf.so.1",ld));
 assert(!nvg_link_fd_resolver(res));
 no("liba.so",2); no("/proc/self/fd/3",2); assert(lastfd==-1);
 nvg_link_freeze();
 assert(nvg_dlopen("liba.so",2)==&modules[1] && modules[1].refs==1); assert(nvg_dlopen("liba.so.1",1)==&modules[1] && modules[1].refs==2);
 assert(!nvg_dlerror());
 assert(nvg_dlopen("libz.so",2)==&modules[128]);
 assert(nvg_dlopen("liba.so",0x1002)==&modules[1]); assert(nvg_dlopen("liba.so",6)==&modules[1]);
 no("liba.so",0); no("liba.so",3); no("liba.so",0x102); no("liba.so",0x2002); no("/x/liba.so",2); no("nope",2); no(NULL,2);
 assert(nvg_dlopen("/proc/self/fd/3",2)==&modules[1]); assert(nvg_dlopen("/proc/self/fd/0",2)==&modules[1] && lastfd==0);
 no("/proc/self/fd/4",2); no("/proc/self/fd/5",2); no("/proc/self/fd/6",2); no("/proc/self/fd/7",2);
 assert(nvg_dlopen("libd.so",2)==&modules[2] && calls==1 && modules[2].refs==1); assert(nvg_dlopen("libd.so",2)==&modules[2] && calls==1);
 mode=1; no("libe.so",2); assert(calls==2 && modules[3].deferred==D_REFUSED && !modules[3].refs); no("libe.so",2); assert(strstr(returned,"refused")); assert(calls==2);
 mode=2; no("libf.so",2); assert(calls==3 && modules[4].deferred==D_REFUSED);
 int fds[2]; assert(!pipe(fds)); nvg_link_trace_enable(); dup2(fds[1],2); assert(nvg_dlopen("/proc/self/fd/3",2));
 char t[512]={0}; assert(read(fds[0],t,511)>0); assert(strstr(t,"op=dlopen_fd name=/proc/self/fd/3 version=liba.so flags=0x2 ok=1"));
 modules[1].refs=UINT_MAX; no("liba.so",2); assert(modules[1].refs==UINT_MAX);
 nvg_link_reset(); nvg_link_enable_worker_scope(); no(NULL,2); nvg_link_freeze();
 assert(nvg_dlopen(NULL,2)==&main_refs && main_refs==1); assert(nvg_dlopen(NULL,0x102)==&main_refs && main_refs==2);
 main_refs=UINT_MAX; no(NULL,2);
 return 0;}
