// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de run_stage (kernel/accel/control/nvga_ctl_all.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/accel/control/nvga_ctl_all.c"

#include <dlfcn.h>
static int fake, tick, killtick, inject, nread;
int clock_gettime(clockid_t c, struct timespec *t){ if(fake){ t->tv_sec=++tick; t->tv_nsec=0; return 0; } int (*r)(clockid_t,struct timespec*)=dlsym(RTLD_NEXT,"clock_gettime"); return r(c,t); }
int kill(pid_t p,int sig){ if(!killtick) killtick=tick; int (*r)(pid_t,int)=dlsym(RTLD_NEXT,"kill"); return r(p,sig); }
ssize_t read(int fd,void*b,size_t n){ nread++; if(inject){ errno=inject; inject=0; return -1; }
 ssize_t (*r)(int,void*,size_t)=dlsym(RTLD_NEXT,"read"); ssize_t k=r(fd,b,n); if(k==0) errno=EINTR; return k; }
static void script(const char *n,const char *body){ FILE*f=fopen(n,"w"); fputs(body,f); fclose(f); }
static char *slurp(const char *n){ static char o[8192]; FILE*f=fopen(n,"r"); size_t r=0; if(f){r=fread(o,1,8191,f); fclose(f);} o[r]=0; return o; }
static struct stage s; static char *out;
static void R(const char *body,int idle,int max){ memset(&s,0,sizeof s); strcpy(s.name,"st"); script("st",body); nread=0;
 FILE*l=fopen("log","w"); run_stage("/bin/sh",&s,idle,max,l); fclose(l); out=slurp("log"); }
int main(void){
 R("echo hola; echo err >&2",5,10); assert(s.verdict==ST_PASS&&s.code==0&&!s.why[0]&&strstr(out,"hola")&&strstr(out,"err"));
 R("exec >&- 2>&-; sleep 1",5,10); assert(s.verdict==ST_PASS&&nread<=2);
 inject=EINTR; R("echo hola; sleep 1",5,10); assert(s.verdict==ST_PASS&&strstr(out,"hola")&&nread==4);
 inject=EIO; R("echo hola; sleep 1",5,10); assert(s.verdict==ST_PASS&&strstr(out,"hola")&&nread==3);
 R("exit 3",5,10); assert(s.verdict==ST_FAIL&&s.code==3&&!strcmp(s.why,"salida 3"));
 R("kill -ABRT $$",5,10); assert(s.verdict==ST_CRASH&&s.code==SIGABRT&&strstr(s.why,"6"));
 fake=1; tick=0; killtick=0; R("exec sleep 6",3,100); fake=0; assert(s.verdict==ST_TIMEOUT&&s.code==SIGINT&&!strcmp(s.why,"sin salida: SIGINT")&&killtick==4);
 R("trap 'exit 0' INT; while :; do echo x; sleep 0.2; done",3,1); assert(s.verdict==ST_TIMEOUT&&s.code==0&&!strcmp(s.why,"demasiado largo: SIGINT")&&s.secs<3);
 R("trap '' INT; while :; do sleep 0.2; done",1,30); assert(s.verdict==ST_TIMEOUT&&s.code==SIGKILL&&!strcmp(s.why,"sin salida: SIGINT, SIGKILL")&&s.secs>=5.8&&s.secs<9);
 strcpy(s.arg,"77"); script("st","echo arg=$1"); FILE*l=fopen("log","w"); run_stage("/bin/sh",&s,5,10,l); fclose(l); assert(strstr(slurp("log"),"arg=77"));
 memset(&s,0,sizeof s); strcpy(s.name,"st"); run_stage("/no/existe",&s,5,10,NULL); assert(s.verdict==ST_FAIL&&s.code==ENOENT&&strstr(s.why,"lanzar"));
 return 0;}
