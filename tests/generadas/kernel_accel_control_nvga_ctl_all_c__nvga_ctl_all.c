// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvga_ctl_all (kernel/accel/control/nvga_ctl_all.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/accel/control/nvga_ctl_all.c"

#include <dlfcn.h>
static void script(const char *n,const char *body){ FILE*f=fopen(n,"w"); fputs(body,f); fclose(f); }
static char *slurp(const char *n){ static char b[4][8192]; static int k; char *o=b[k++&3]; FILE*f=fopen(n,"r"); size_t r=0; if(f){r=fread(o,1,8191,f); fclose(f);} o[r]=0; return o; }
static int root=1, self_fail, ws_n, ws_seq[32], xid_i, xid_seq[32]; static char order[1024];
int _NSGetExecutablePath(char*b,uint32_t*n){ if(self_fail) return -1; strcpy(b,"/bin/sh"); return 0; }
uid_t geteuid(void){ return root?0:501; }
int proc_listallpids(void*b,int sz){ if(!b) return 1; int w=ws_seq[ws_n]; ((int*)b)[0]=w; if(ws_n<31) ws_n++; return w?1:0; }
int proc_pidinfo(int pid,int f,uint64_t a,void*b,int sz){ struct proc_bsdshortinfo*bi=b; memset(bi,0,sz); strcpy(bi->pbsi_comm,"WindowServer"); return sz; }
int posix_spawn(pid_t*p,const char*path,const posix_spawn_file_actions_t*fa,const posix_spawnattr_t*at,char*const av[],char*const ev[]){
 int (*r)(pid_t*,const char*,const posix_spawn_file_actions_t*,const posix_spawnattr_t*,char*const*,char*const*)=dlsym(RTLD_NEXT,"posix_spawn");
 if(!strcmp(path,"/usr/bin/log")){ int x=xid_seq[xid_i]; if(xid_i<31) xid_i++; char c[200];
  if(x<0) strcpy(c,"exit 1"); else sprintf(c,"i=0; while [ $i -lt %d ]; do echo 'NVRM: Xid'; i=$((i+1)); done",x);
  char*a[]={"sh","-c",c,NULL}; return r(p,"/bin/sh",fa,at,a,ev); }
 sprintf(order+strlen(order),"%s%s%s,",av[1],av[2]?":":"",av[2]?av[2]:""); return r(p,path,fa,at,av,ev); }
static void reset(void){ root=1; self_fail=0; order[0]=0; ws_n=xid_i=0; for(int i=0;i<32;i++){ws_seq[i]=100; xid_seq[i]=0;} 
 const char*n[]={"publish","surf","hold","cpulock","ce","flip"}; for(int i=0;i<6;i++) script(n[i],"exit 0"); }
static int A(const char*a1,const char*a2,const char*a3,const char*a4){ char*v[]={"nvga_ctl","all",(char*)a1,(char*)a2,(char*)a3,(char*)a4,0};
 int c=2; while(v[c]) c++; fflush(stdout); freopen("out","w",stdout); order[0]=0; ws_n=xid_i=0; int rc=nvga_ctl_all(c,v); fflush(stdout); return rc; }
#define HAS(s) assert(strstr(slurp("out"),s))
int main(void){
 reset(); assert(A(0,0,0,0)==0); assert(!strcmp(order,"publish,surf,hold,cpulock,ce:40,ce:256,flip:240,")); HAS("7 PASS, 0 con fallo, 0 saltadas");
 root=0; assert(A(0,0,0,0)==3); assert(!strcmp(order,"publish,surf,hold,cpulock,")); HAS("INCOMPLETO: 4 PASS, 0 con fallo, 3 saltadas"); root=1;
 assert(A("--only","surf,flip","--frames","5")==0); assert(!strcmp(order,"surf,flip:5,"));
 assert(A("--skip","publish,surf,hold,cpulock","--ce","8")==0); assert(!strcmp(order,"ce:8,flip:240,"));
 assert(A("--only","ce","--ce","1,2,3,4,5,6,7,8,9,10,11,12,13")==0); assert(strstr(order,"ce:11,")&&!strstr(order,"ce:12"));
 assert(A("--bogus","1",0,0)==2); assert(A("--only",0,0,0)==2); assert(A("--only","zz",0,0)==2); assert(A("--skip","zz",0,0)==2);
 assert(A("--idle","0",0,0)==2); assert(A("--max","0",0,0)==2); assert(A("--frames","0",0,0)==2);
 assert(A("--ce","0",0,0)==2); assert(A("--ce",",4",0,0)==2); assert(A("--ce","000000000000000000000001",0,0)==2);
 assert(A("--skip","publish,surf,hold,cpulock,ce,flip",0,0)==2); assert(!order[0]);
 script("surf","exit 1"); assert(A("--only","publish,surf,hold",0,0)==1); assert(!strcmp(order,"publish,surf,hold,")); HAS("2 PASS, 1 con fallo, 0 saltadas\n");
 reset(); script("surf","kill -ABRT $$"); assert(A(0,0,0,0)==1); assert(!strcmp(order,"publish,surf,")); HAS("parado: surf CRASH");
 reset(); script("publish","exec sleep 5"); assert(A("--idle","1","--only","publish,surf")==1); assert(!strcmp(order,"publish,")); HAS("parado: publish TIMEOUT");
 reset(); xid_seq[1]=2; assert(A(0,0,0,0)==1); assert(!strcmp(order,"publish,")); HAS("2 Xid nuevo(s) en el log tras publish");
 reset(); for(int i=0;i<32;i++) xid_seq[i]=3; assert(A(0,0,0,0)==0);
 reset(); for(int i=0;i<32;i++) xid_seq[i]=-1; assert(A("--only","surf",0,0)==0); HAS("no se pudo leer el log");
 reset(); ws_seq[1]=200; assert(A(0,0,0,0)==1); assert(!strcmp(order,"publish,")); HAS("WindowServer reiniciado tras publish (pid 100 -> 200)");
 reset(); ws_seq[1]=0; assert(A(0,0,0,0)==1); HAS("WindowServer caído");
 reset(); ws_seq[0]=0; assert(A(0,0,0,0)==0);
 reset(); assert(A("--log","dir","--only","surf,ce")==0); assert(strstr(slurp("dir/resumen.txt"),"3 PASS")); assert(slurp("dir/1-surf.txt")[0]&&slurp("dir/2-ce-40.txt")[0]);
 assert(A("--log","/no/existe/x",0,0)==1); assert(!order[0]);
 reset(); self_fail=1; assert(A(0,0,0,0)==1); assert(!order[0]);
 return 0;}
