// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_worker_fault_install (native/fault_bridge.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/fault_bridge.c"


#include <errno.h>

#include <assert.h>
#include <sys/wait.h>
#include <stdlib.h>
#include <string.h>
#include <dlfcn.h>
static int fail;
int sigaction(int s,const struct sigaction *restrict a,struct sigaction *restrict o){
 if(fail){errno=EINVAL;return -1;}
 int (*real)(int,const struct sigaction*,struct sigaction*)=dlsym(RTLD_NEXT,"sigaction");return real(s,a,o);}
static int again=-1;static void on(int s){(void)s;again=nvg_worker_fault_install();}
int main(void){
 assert(nvg_worker_fault_install()==0);
 stack_t ss;assert(!sigaltstack(NULL,&ss));assert(ss.ss_sp==(void*)altstack&&ss.ss_size==65536&&!(ss.ss_flags&SS_DISABLE));
 int s[]={SIGSEGV,SIGBUS,SIGILL,SIGFPE,SIGTRAP};
 for(int i=0;i<5;i++){struct sigaction a;assert(!sigaction(s[i],NULL,&a));assert(a.sa_sigaction==report);
  assert(sigismember(&a.sa_mask,SIGINT)==1&&sigismember(&a.sa_mask,SIGTERM)==1);}
 for(int i=0;i<5;i++){int p[2];assert(!pipe(p));pid_t c=fork();assert(c>=0);
  if(!c){dup2(p[1],2);close(p[0]);raise(s[i]);_exit(3);}
  close(p[1]);char b[2000];ssize_t n,t=0;while((n=read(p[0],b+t,sizeof b-1-t))>0)t+=n;b[t]=0;int st;waitpid(c,&st,0);
  assert(WIFEXITED(st)&&WEXITSTATUS(st)==128+s[i]);assert(!strncmp(b,"NVG_FAULT ",10));close(p[0]);}
 /* SA_RESETHAND and SA_ONSTACK */
 struct sigaction a;sigaction(SIGILL,NULL,&a);assert(a.sa_flags&SA_ONSTACK);
 pid_t c=fork();if(!c){struct sigaction o;sigaction(SIGILL,NULL,&o);_exit((o.sa_flags&SA_SIGINFO)?0:1);}int st;waitpid(c,&st,0);assert(!WEXITSTATUS(st));
 for(int i=0;i<5;i++){struct sigaction q;sigaction(s[i],NULL,&q);}
 struct sigaction u;memset(&u,0,sizeof u);u.sa_handler=on;u.sa_flags=SA_ONSTACK;assert(!sigaction(SIGUSR1,&u,NULL));raise(SIGUSR1);assert(again==EPERM);
 fail=1;assert(nvg_worker_fault_install()==EINVAL);
 return 0;}
